#include "chatserver.h"
#include "logger.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QMutexLocker>
#include <QThread>

ChatServer::ChatServer(QObject *parent)
    : QTcpServer(parent)
    , m_slots(proto::kMaxClients)
{
}

ChatServer::~ChatServer()
{
    stopServer();
}

bool ChatServer::startServer(quint16 port, int threadCount)
{
    if (isListening())
        return false;

    if (threadCount < 1)
        threadCount = 1;

    // ---- 建线程池：固定 N 个线程，每个线程一个 ChatWorker ----
    for (int i = 0; i < threadCount; ++i) {
        QThread *thread = new QThread(this);
        thread->setObjectName(QStringLiteral("chat-worker-%1").arg(i));

        ChatWorker *worker = new ChatWorker(i);
        worker->moveToThread(thread);

        connect(worker, &ChatWorker::joined, this, &ChatServer::onWorkerJoined);
        connect(worker, &ChatWorker::chatReceived, this, &ChatServer::onWorkerChat);
        connect(worker, &ChatWorker::privateReceived, this, &ChatServer::onWorkerPrivate);
        connect(worker, &ChatWorker::listRequested, this, &ChatServer::onWorkerList);
        connect(worker, &ChatWorker::sessionEnded, this, &ChatServer::onWorkerEnded);
        connect(worker, &ChatWorker::logLine, this, &ChatServer::logLine);
        connect(this, &ChatServer::packetFor, worker, &ChatWorker::sendPacket);
        connect(this, &ChatServer::broadcastPacket, worker, &ChatWorker::broadcastPacket);

        thread->start();
        m_threads.append(thread);
        m_workers.append(worker);
    }

    if (!listen(QHostAddress::Any, port)) {
        log(QStringLiteral("监听端口 %1 失败: %2").arg(port).arg(errorString()));
        destroyWorkers();
        emit statusChanged(false, QStringLiteral("启动失败：%1").arg(errorString()));
        return false;
    }

    log(QStringLiteral("服务器启动成功，监听 0.0.0.0:%1，工作线程 %2 个，并发上限 %3")
            .arg(port)
            .arg(threadCount)
            .arg(proto::kMaxClients));
    emit statusChanged(true, QStringLiteral("监听中 0.0.0.0:%1").arg(port));
    emit statsChanged(0, m_totalServed, m_broadcastCount);
    return true;
}

void ChatServer::stopServer()
{
    if (!isListening() && m_threads.isEmpty())
        return;

    if (isListening())
        close();   // 先停止 accept，避免关的过程中又有新连接进来

    log(QStringLiteral("收到停止指令，向 %1 个在线客户端发送关闭通知").arg(onlineCount()));

    const QList<ChatWorker *> workers = m_workers;
    for (ChatWorker *worker : workers) {
        if (worker->thread() && worker->thread()->isRunning()) {
            QMetaObject::invokeMethod(worker, "shutdownAll", Qt::BlockingQueuedConnection,
                                      Q_ARG(QString, QStringLiteral("服务器关闭")));
        }
    }

    destroyWorkers();

    int pending = 0;
    {
        QMutexLocker locker(&m_mutex);
        pending = m_clients.size();
        m_clients.clear();
    }
    if (pending > 0)
        m_slots.release(pending);   // 把信号量的额度还回去，便于再次启动

    m_broadcastCount = 0;
    emit clientsChanged();
    emit statsChanged(0, m_totalServed, 0);
    emit statusChanged(false, QStringLiteral("服务已停止"));
    log(QStringLiteral("服务器已停止"));
}

int ChatServer::onlineCount() const
{
    QMutexLocker locker(&m_mutex);
    return m_clients.size();
}

QList<QStringList> ChatServer::clientTable() const
{
    QList<QStringList> rows;
    QMutexLocker locker(&m_mutex);
    for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it) {
        QStringList row;
        row << it.value().name
            << it.value().peer
            << it.value().since.toString(QStringLiteral("HH:mm:ss"))
            << QString::number(it.value().messages);
        rows << row;
    }
    return rows;
}

/*
 * 关键点：重写 incomingConnection 后，我们自己拿到裸的描述符，
 * 不在主线程 new QTcpSocket，而是把它交给工作线程去创建。
 */
void ChatServer::incomingConnection(qintptr socketDescriptor)
{
    if (!m_slots.tryAcquire(1)) {
        // 信号量拿不到额度说明并发已经打满，礼貌拒绝而不是硬撑
        QTcpSocket rejected;
        rejected.setSocketDescriptor(socketDescriptor);
        QJsonObject err = proto::make(QStringLiteral("error"));
        err.insert(QStringLiteral("text"), QStringLiteral("服务器繁忙，并发已满，请稍后重试"));
        rejected.write(proto::pack(err));
        rejected.flush();
        rejected.waitForBytesWritten(300);
        rejected.disconnectFromHost();
        log(QStringLiteral("拒绝新连接：并发已达上限 %1").arg(proto::kMaxClients));
        return;
    }

    const quint64 id = m_nextId++;
    ChatWorker *worker = pickWorker();

    log(QStringLiteral("接入新连接 #%1，分配给工作线程 %2（该线程当前 %3 个会话）")
            .arg(id)
            .arg(worker->index())
            .arg(worker->sessionCount()));

    QMetaObject::invokeMethod(worker, "startSession", Qt::QueuedConnection,
                              Q_ARG(quint64, id), Q_ARG(qint64, socketDescriptor));
}

ChatWorker *ChatServer::pickWorker() const
{
    ChatWorker *best = m_workers.first();
    for (ChatWorker *worker : m_workers) {
        if (worker->sessionCount() < best->sessionCount())
            best = worker;
    }
    return best;
}

void ChatServer::onWorkerJoined(quint64 id, const QString &name, const QString &peer)
{
    QString finalName;
    int online = 0;
    {
        QMutexLocker locker(&m_mutex);
        finalName = uniqueName(name);
        ClientInfo info;
        info.name = finalName;
        info.peer = peer;
        info.since = QDateTime::currentDateTime();
        m_clients.insert(id, info);
        ++m_totalServed;
        online = m_clients.size();
    }

    log(QStringLiteral("客户端加入 #%1 昵称=%2 地址=%3 当前在线=%4")
            .arg(id)
            .arg(finalName, peer)
            .arg(online));

    const QStringList names = onlineNames();

    QJsonObject ok = proto::make(QStringLiteral("join_ok"));
    ok.insert(QStringLiteral("id"), QString::number(id));
    ok.insert(QStringLiteral("name"), finalName);
    ok.insert(QStringLiteral("users"), QJsonArray::fromStringList(names));
    ok.insert(QStringLiteral("online"), online);
    sendTo(id, ok);

    broadcastUserList();

    QJsonObject sys = proto::make(QStringLiteral("system"));
    sys.insert(QStringLiteral("text"), QStringLiteral("「%1」加入了聊天室").arg(finalName));
    sys.insert(QStringLiteral("time"), proto::nowTime());
    broadcastJson(sys);

    emit clientsChanged();
    emit statsChanged(online, m_totalServed, m_broadcastCount);
}

void ChatServer::onWorkerChat(quint64 id, const QString &text)
{
    QString from;
    int online = 0;
    {
        QMutexLocker locker(&m_mutex);
        auto it = m_clients.find(id);
        if (it == m_clients.end())
            return;
        it->messages += 1;
        from = it->name;
        online = m_clients.size();
    }

    ++m_broadcastCount;

    QJsonObject msg = proto::make(QStringLiteral("chat"));
    msg.insert(QStringLiteral("from"), from);
    msg.insert(QStringLiteral("text"), text);
    msg.insert(QStringLiteral("time"), proto::nowTime());
    msg.insert(QStringLiteral("seq"), QString::number(m_broadcastCount));
    broadcastJson(msg);

    log(QStringLiteral("广播 #%1 发送者=%2 长度=%3 在线=%4")
            .arg(m_broadcastCount)
            .arg(from)
            .arg(text.size())
            .arg(online));

    emit statsChanged(online, m_totalServed, m_broadcastCount);
}

void ChatServer::onWorkerPrivate(quint64 id, const QString &target, const QString &text)
{
    QString from;
    quint64 targetId = 0;
    {
        QMutexLocker locker(&m_mutex);
        auto it = m_clients.find(id);
        if (it == m_clients.end())
            return;
        from = it->name;
        it->messages += 1;

        for (auto tit = m_clients.constBegin(); tit != m_clients.constEnd(); ++tit) {
            if (tit.value().name.compare(target, Qt::CaseInsensitive) == 0) {
                targetId = tit.key();
                break;
            }
        }
    }

    if (targetId == 0) {
        sendError(id, QStringLiteral("用户「%1」不在线").arg(target));
        log(QStringLiteral("私聊失败：%1 -> %2（目标不在线）").arg(from, target));
        return;
    }

    QJsonObject msg = proto::make(QStringLiteral("private"));
    msg.insert(QStringLiteral("from"), from);
    msg.insert(QStringLiteral("to"), target);
    msg.insert(QStringLiteral("text"), text);
    msg.insert(QStringLiteral("time"), proto::nowTime());
    sendTo(targetId, msg);

    log(QStringLiteral("私聊 发送者=%1 接收者=%2 长度=%3").arg(from, target).arg(text.size()));
}

void ChatServer::onWorkerList(quint64 id)
{
    QJsonObject pkt = proto::make(QStringLiteral("userlist"));
    pkt.insert(QStringLiteral("users"), QJsonArray::fromStringList(onlineNames()));
    pkt.insert(QStringLiteral("online"), onlineCount());
    sendTo(id, pkt);
}

void ChatServer::onWorkerEnded(quint64 id, const QString &reason)
{
    QString name;
    bool existed = false;
    int online = 0;
    {
        QMutexLocker locker(&m_mutex);
        auto it = m_clients.find(id);
        if (it != m_clients.end()) {
            name = it->name;
            m_clients.erase(it);
            existed = true;
        }
        online = m_clients.size();
    }

    if (!existed)
        return;   // 已经由 stopServer 统一清理过，避免重复释放信号量

    m_slots.release(1);

    log(QStringLiteral("客户端离开 #%1 昵称=%2 原因=%3 当前在线=%4")
            .arg(id)
            .arg(name, reason)
            .arg(online));

    broadcastUserList();

    QJsonObject sys = proto::make(QStringLiteral("system"));
    sys.insert(QStringLiteral("text"), QStringLiteral("「%1」离开了聊天室（%2）").arg(name, reason));
    sys.insert(QStringLiteral("time"), proto::nowTime());
    broadcastJson(sys);

    emit clientsChanged();
    emit statsChanged(online, m_totalServed, m_broadcastCount);
}

void ChatServer::announce(const QString &text)
{
    const QString body = text.trimmed().left(200);
    if (body.isEmpty())
        return;

    ++m_broadcastCount;

    QJsonObject sys = proto::make(QStringLiteral("system"));
    sys.insert(QStringLiteral("text"), QStringLiteral("【系统公告】%1").arg(body));
    sys.insert(QStringLiteral("time"), proto::nowTime());
    broadcastJson(sys);

    log(QStringLiteral("广播公告 #%1 内容=%2 在线=%3")
            .arg(m_broadcastCount)
            .arg(body)
            .arg(onlineCount()));
}

void ChatServer::broadcastJson(const QJsonObject &obj)
{
    emit broadcastPacket(proto::pack(obj));
}

void ChatServer::sendTo(quint64 id, const QJsonObject &obj)
{
    emit packetFor(id, proto::pack(obj));
}

void ChatServer::sendError(quint64 id, const QString &text)
{
    QJsonObject err = proto::make(QStringLiteral("error"));
    err.insert(QStringLiteral("text"), text);
    sendTo(id, err);
}

void ChatServer::broadcastUserList()
{
    QJsonObject pkt = proto::make(QStringLiteral("userlist"));
    pkt.insert(QStringLiteral("users"), QJsonArray::fromStringList(onlineNames()));
    pkt.insert(QStringLiteral("online"), onlineCount());
    broadcastJson(pkt);
}

QStringList ChatServer::onlineNames() const
{
    QStringList names;
    {
        QMutexLocker locker(&m_mutex);
        for (const ClientInfo &info : m_clients)
            names << info.name;
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

QString ChatServer::uniqueName(const QString &base) const
{
    // 调用前必须已经持有 m_mutex
    QString candidate = base.left(proto::kMaxNameLength);
    if (!m_clients.isEmpty()) {
        bool used = false;
        int suffix = 2;
        QString name = candidate;
        forever {
            used = false;
            for (const ClientInfo &info : m_clients) {
                if (info.name.compare(name, Qt::CaseInsensitive) == 0) {
                    used = true;
                    break;
                }
            }
            if (!used)
                break;
            name = QStringLiteral("%1#%2").arg(candidate).arg(suffix++);
        }
        candidate = name;
    }
    return candidate;
}

void ChatServer::destroyWorkers()
{
    for (QThread *thread : m_threads) {
        if (thread->isRunning()) {
            thread->quit();
            if (!thread->wait(3000))
                thread->terminate();
        }
    }
    qDeleteAll(m_workers);
    m_workers.clear();
    qDeleteAll(m_threads);
    m_threads.clear();
}

void ChatServer::log(const QString &text)
{
    SLOG(text);
    emit logLine(QStringLiteral("[%1] %2").arg(proto::nowTime(), text));
}
