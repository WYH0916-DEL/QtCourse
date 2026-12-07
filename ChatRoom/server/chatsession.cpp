#include "chatsession.h"

#include <QDateTime>
#include <QHostAddress>
#include <QThread>

ChatSession::ChatSession(quint64 id, qint64 socketDescriptor, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_descriptor(socketDescriptor)
{
    // 注意：构造函数是在工作线程里被调用的，所以这里 new 出来的
    // socket 和定时器天然属于该工作线程。
    m_socket = new QTcpSocket(this);

    m_flushTimer = new QTimer(this);
    m_flushTimer->setSingleShot(true);
    m_flushTimer->setInterval(0);
    connect(m_flushTimer, &QTimer::timeout, this, &ChatSession::flushQueue);

    m_idleTimer = new QTimer(this);
    m_idleTimer->setInterval(2000);
    connect(m_idleTimer, &QTimer::timeout, this, &ChatSession::checkAlive);
}

ChatSession::~ChatSession()
{
    if (m_socket) {
        m_socket->abort();
    }
}

void ChatSession::start()
{
    if (!m_socket->setSocketDescriptor(m_descriptor)) {
        writeLog(QStringLiteral("会话 #%1 初始化失败: %2").arg(m_id).arg(m_socket->errorString()));
        emit sessionEnded(m_id, QStringLiteral("socket 初始化失败"));
        deleteLater();
        return;
    }

    m_peer = QStringLiteral("%1:%2")
                 .arg(m_socket->peerAddress().toString())
                 .arg(m_socket->peerPort());
    m_lastActive = QDateTime::currentMSecsSinceEpoch();

    connect(m_socket, &QTcpSocket::readyRead, this, &ChatSession::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &ChatSession::onDisconnected);
    connect(m_socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, &ChatSession::onSocketError);

    m_idleTimer->start();
    writeLog(QStringLiteral("新连接 #%1 来自 %2（工作线程：%3）")
                 .arg(m_id)
                 .arg(m_peer)
                 .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()), 0, 16));
}

void ChatSession::deliver(quint64 targetId, const QByteArray &data)
{
    if (targetId != m_id || m_closing)
        return;

    enqueue(data);
}

void ChatSession::enqueue(const QByteArray &data)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;

    m_pending.append(data);

    if (m_pending.size() > proto::kMaxQueueDepth) {
        // 慢客户端保护：待发队列堆到上限说明对端长期不收数据，
        // 继续堆下去会吃掉服务器内存，这里直接踢掉。
        writeLog(QStringLiteral("会话 #%1 发送队列溢出（%2 条），主动断开")
                     .arg(m_id)
                     .arg(m_pending.size()));
        closeWithReason(QStringLiteral("发送队列溢出"));
        return;
    }

    if (!m_flushTimer->isActive())
        m_flushTimer->start();   // 0ms 单次触发，合并同一轮里的多次下发
}

void ChatSession::flushQueue()
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;

    // 水位控制：内核发送缓冲还没被消费完时先别继续塞，
    // 等 bytesWritten 之后下一轮 flush 再补。
    while (!m_pending.isEmpty() && m_socket->bytesToWrite() < proto::kMaxPendingBytes) {
        m_socket->write(m_pending.takeFirst());
    }

    if (!m_pending.isEmpty() && !m_flushTimer->isActive())
        m_flushTimer->start(10);
}

void ChatSession::onReadyRead()
{
    m_lastActive = QDateTime::currentMSecsSinceEpoch();
    m_buffer.append(m_socket->readAll());

    int pos = -1;
    while ((pos = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(pos).trimmed();
        m_buffer.remove(0, pos + 1);

        if (line.isEmpty())
            continue;

        if (line.size() > proto::kMaxLineLength) {
            writeLog(QStringLiteral("会话 #%1 收到超长报文（%2 字节），断开").arg(m_id).arg(line.size()));
            closeWithReason(QStringLiteral("报文超长"));
            return;
        }

        QJsonObject obj;
        if (!proto::unpack(line, &obj)) {
            writeLog(QStringLiteral("会话 #%1 收到非法 JSON，已忽略: %2")
                         .arg(m_id)
                         .arg(QString::fromUtf8(line.left(80))));
            QJsonObject err = proto::make(QStringLiteral("error"));
            err.insert(QStringLiteral("text"), QStringLiteral("消息格式错误"));
            enqueue(proto::pack(err));
            continue;
        }

        handlePacket(obj);
        if (m_closing)
            return;
    }

    // 单包过大保护：半包一直等不到换行，说明对端不按协议发
    if (m_buffer.size() > proto::kMaxLineLength) {
        writeLog(QStringLiteral("会话 #%1 半包超限，断开").arg(m_id));
        closeWithReason(QStringLiteral("半包超限"));
    }
}

void ChatSession::handlePacket(const QJsonObject &obj)
{
    const QString type = obj.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("join")) {
        QString nick = obj.value(QStringLiteral("name")).toString().trimmed();
        if (nick.isEmpty()) {
            QJsonObject err = proto::make(QStringLiteral("error"));
            err.insert(QStringLiteral("text"), QStringLiteral("昵称不能为空"));
            enqueue(proto::pack(err));
            return;
        }
        nick = nick.left(proto::kMaxNameLength);
        m_name = nick;
        emit joined(m_id, nick, m_peer);
        return;
    }

    if (type == QLatin1String("chat")) {
        QString text = obj.value(QStringLiteral("text")).toString().simplified();
        if (text.isEmpty())
            return;
        text = text.left(proto::kMaxTextLength);
        ++m_messageCount;
        emit chatReceived(m_id, text);
        return;
    }

    if (type == QLatin1String("private")) {
        const QString target = obj.value(QStringLiteral("to")).toString().trimmed();
        QString text = obj.value(QStringLiteral("text")).toString().simplified();
        if (target.isEmpty() || text.isEmpty())
            return;
        ++m_messageCount;
        emit privateReceived(m_id, target, text.left(proto::kMaxTextLength));
        return;
    }

    if (type == QLatin1String("list")) {
        emit listRequested(m_id);
        return;
    }

    if (type == QLatin1String("ping")) {
        QJsonObject pong = proto::make(QStringLiteral("pong"));
        pong.insert(QStringLiteral("time"), proto::nowTime());
        enqueue(proto::pack(pong));
        return;
    }

    if (type == QLatin1String("quit")) {
        closeWithReason(QStringLiteral("客户端主动退出"));
        return;
    }

    writeLog(QStringLiteral("会话 #%1 未知消息类型: %2").arg(m_id).arg(type));
}

void ChatSession::checkAlive()
{
    if (m_closing)
        return;

    const qint64 idle = QDateTime::currentMSecsSinceEpoch() - m_lastActive;
    if (idle > proto::kClientTimeout) {
        // 拔网线、进程被强杀这类情况收不到 FIN，只能靠心跳兜底
        writeLog(QStringLiteral("会话 #%1 心跳超时（%2 ms 无数据），判定异常断开")
                     .arg(m_id)
                     .arg(idle));
        closeWithReason(QStringLiteral("心跳超时"));
    }
}

void ChatSession::onDisconnected()
{
    if (m_closing)
        return;

    m_closing = true;
    m_idleTimer->stop();
    writeLog(QStringLiteral("会话 #%1 对端关闭连接").arg(m_id));
    emit sessionEnded(m_id, QStringLiteral("对端关闭连接"));
    deleteLater();
}

void ChatSession::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    if (m_closing)
        return;

    writeLog(QStringLiteral("会话 #%1 socket 错误: %2").arg(m_id).arg(m_socket->errorString()));
    closeWithReason(QStringLiteral("socket 错误"));
}

void ChatSession::closeWithReason(const QString &reason)
{
    if (m_closing)
        return;

    m_closing = true;
    m_idleTimer->stop();
    m_flushTimer->stop();

    // 尽量把队列里剩下的数据吐出去再断，避免客户端收不到“被踢”的原因
    if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState) {
        for (const QByteArray &data : m_pending)
            m_socket->write(data);
        m_pending.clear();
        m_socket->flush();
        m_socket->disconnectFromHost();
    }

    emit sessionEnded(m_id, reason);
    deleteLater();
}

void ChatSession::writeLog(const QString &text)
{
    emit logLine(text);
}
