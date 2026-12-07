#include "chatclient.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonArray>

ChatClient::ChatClient(QObject *parent)
    : QObject(parent)
{
    m_socket = new QTcpSocket(this);

    connect(m_socket, &QTcpSocket::connected, this, &ChatClient::onConnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &ChatClient::onReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &ChatClient::onDisconnected);
    connect(m_socket, QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::error),
            this, &ChatClient::onSocketError);

    m_pingTimer = new QTimer(this);
    m_pingTimer->setInterval(proto::kHeartbeatInterval);
    connect(m_pingTimer, &QTimer::timeout, this, &ChatClient::onHeartbeat);

    m_connectTimer = new QTimer(this);
    m_connectTimer->setSingleShot(true);
    m_connectTimer->setInterval(proto::kConnectTimeout);
    connect(m_connectTimer, &QTimer::timeout, this, &ChatClient::onConnectTimeout);
}

void ChatClient::connectToServer(const QString &host, quint16 port, const QString &nick)
{
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        m_socket->abort();

    m_pendingNick = nick;
    m_serverAddress = QStringLiteral("%1:%2").arg(host).arg(port);
    m_socket->connectToHost(host, port);
    m_connectTimer->start();     // 连不上的时候给个明确的超时提示，而不是一直等
}

void ChatClient::disconnectFromServer()
{
    stopTimers();
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        QJsonObject quit = proto::make(QStringLiteral("quit"));
        m_socket->write(proto::pack(quit));
        m_socket->flush();
        m_socket->disconnectFromHost();
    }
    m_connected = false;
}

void ChatClient::onConnected()
{
    m_connectTimer->stop();
    m_connected = true;
    m_lastRx = QDateTime::currentMSecsSinceEpoch();

    QJsonObject join = proto::make(QStringLiteral("join"));
    join.insert(QStringLiteral("name"), m_pendingNick);
    m_socket->write(proto::pack(join));

    m_pingTimer->start();
    emit connectedToServer(m_serverAddress);
}

void ChatClient::onReadyRead()
{
    m_lastRx = QDateTime::currentMSecsSinceEpoch();
    m_buffer.append(m_socket->readAll());

    int pos = -1;
    while ((pos = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(pos).trimmed();
        m_buffer.remove(0, pos + 1);
        if (line.isEmpty())
            continue;

        if (line.size() > proto::kMaxLineLength) {
            m_buffer.clear();
            emit systemMessage(QStringLiteral("收到异常数据，已丢弃"));
            continue;
        }

        QJsonObject obj;
        if (!proto::unpack(line, &obj)) {
            emit systemMessage(QStringLiteral("收到无法解析的消息，已忽略"));
            continue;
        }
        handlePacket(obj);
    }
}

void ChatClient::handlePacket(const QJsonObject &obj)
{
    const QString type = obj.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("join_ok")) {
        m_selfName = obj.value(QStringLiteral("name")).toString();
        emit selfNameChanged(m_selfName);
        QStringList users;
        for (const QJsonValue &v : obj.value(QStringLiteral("users")).toArray())
            users << v.toString();
        emit userListUpdated(users);
        return;
    }

    if (type == QLatin1String("userlist")) {
        QStringList users;
        for (const QJsonValue &v : obj.value(QStringLiteral("users")).toArray())
            users << v.toString();
        emit userListUpdated(users);
        return;
    }

    if (type == QLatin1String("chat")) {
        emit chatMessage(obj.value(QStringLiteral("from")).toString(),
                         obj.value(QStringLiteral("text")).toString(),
                         obj.value(QStringLiteral("time")).toString(),
                         false, false);
        return;
    }

    if (type == QLatin1String("private")) {
        emit chatMessage(obj.value(QStringLiteral("from")).toString(),
                         obj.value(QStringLiteral("text")).toString(),
                         obj.value(QStringLiteral("time")).toString(),
                         true, true);
        return;
    }

    if (type == QLatin1String("system")) {
        emit systemMessage(obj.value(QStringLiteral("text")).toString());
        return;
    }

    if (type == QLatin1String("error")) {
        emit systemMessage(QStringLiteral("【错误】%1").arg(obj.value(QStringLiteral("text")).toString()));
        return;
    }

    if (type == QLatin1String("pong"))
        return;
}

void ChatClient::sendChat(const QString &text)
{
    if (!m_connected || text.trimmed().isEmpty())
        return;

    QJsonObject msg = proto::make(QStringLiteral("chat"));
    msg.insert(QStringLiteral("text"), text.left(proto::kMaxTextLength));
    m_socket->write(proto::pack(msg));
}

void ChatClient::sendPrivate(const QString &target, const QString &text)
{
    if (!m_connected || target.isEmpty() || text.trimmed().isEmpty())
        return;

    QJsonObject msg = proto::make(QStringLiteral("private"));
    msg.insert(QStringLiteral("to"), target);
    msg.insert(QStringLiteral("text"), text.left(proto::kMaxTextLength));
    m_socket->write(proto::pack(msg));
}

void ChatClient::onHeartbeat()
{
    if (!m_connected)
        return;

    QJsonObject ping = proto::make(QStringLiteral("ping"));
    m_socket->write(proto::pack(ping));

    const qint64 idle = QDateTime::currentMSecsSinceEpoch() - m_lastRx;
    if (idle > proto::kServerTimeout) {
        // 服务器进程被强杀时本机不会立刻收到 FIN，靠心跳兜底
        stopTimers();
        m_connected = false;
        m_socket->abort();
        emit connectionLost(QStringLiteral("与服务器的连接已中断（%1 秒未收到数据）").arg(idle / 1000));
    }
}

void ChatClient::onConnectTimeout()
{
    if (m_connected)
        return;

    m_socket->abort();
    emit connectFailed(QStringLiteral("连接 %1 超时，请检查服务端是否已启动").arg(m_serverAddress));
}

void ChatClient::onDisconnected()
{
    stopTimers();
    if (m_connected) {
        m_connected = false;
        emit connectionLost(QStringLiteral("服务器已关闭连接"));
    }
}

void ChatClient::onSocketError(QAbstractSocket::SocketError error)
{
    if (m_connected)
        return;   // 已连接后的错误交给 disconnected / 心跳处理

    m_connectTimer->stop();

    QString reason;
    switch (error) {
    case QAbstractSocket::ConnectionRefusedError:
        reason = QStringLiteral("服务器拒绝连接，请确认服务端已启动、端口填写正确");
        break;
    case QAbstractSocket::HostNotFoundError:
        reason = QStringLiteral("找不到服务器地址，请检查 IP 或主机名");
        break;
    case QAbstractSocket::NetworkError:
        reason = QStringLiteral("网络不可达，请检查本机网络连接");
        break;
    default:
        reason = m_socket->errorString();
        break;
    }

    emit connectFailed(QStringLiteral("连接失败：%1").arg(reason));
}

void ChatClient::stopTimers()
{
    m_pingTimer->stop();
    m_connectTimer->stop();
}
