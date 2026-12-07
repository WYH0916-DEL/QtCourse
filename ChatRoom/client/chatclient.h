#ifndef CHATCLIENT_H
#define CHATCLIENT_H

#include "protocol.h"

#include <QAbstractSocket>
#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>

/*
 * ChatClient 封装客户端的网络行为，界面只负责显示。
 * 连接、断线、心跳、JSON 收发都在这里处理，主线程里全部是异步的，
 * 不会出现 connect 之后界面转圈卡住的情况。
 */
class ChatClient : public QObject
{
    Q_OBJECT

public:
    explicit ChatClient(QObject *parent = nullptr);

    void connectToServer(const QString &host, quint16 port, const QString &nick);
    void disconnectFromServer();
    void sendChat(const QString &text);
    void sendPrivate(const QString &target, const QString &text);

    bool isConnected() const { return m_connected; }
    QString selfName() const { return m_selfName; }
    QString serverAddress() const { return m_serverAddress; }

signals:
    void connectedToServer(const QString &server);
    void connectFailed(const QString &reason);
    void connectionLost(const QString &reason);
    void selfNameChanged(const QString &name);
    void userListUpdated(const QStringList &users);
    void chatMessage(const QString &from, const QString &text, const QString &time,
                     bool isPrivate, bool toMe);
    void systemMessage(const QString &text);

private slots:
    void onConnected();
    void onReadyRead();
    void onDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void onHeartbeat();
    void onConnectTimeout();

private:
    void handlePacket(const QJsonObject &obj);
    void stopTimers();

    QTcpSocket *m_socket = nullptr;
    QTimer *m_pingTimer = nullptr;
    QTimer *m_connectTimer = nullptr;
    QByteArray m_buffer;

    QString m_pendingNick;
    QString m_selfName;
    QString m_serverAddress;
    qint64 m_lastRx = 0;
    bool m_connected = false;
};

#endif // CHATCLIENT_H
