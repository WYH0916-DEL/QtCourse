#ifndef CHATSESSION_H
#define CHATSESSION_H

#include "protocol.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>
#include <QTcpSocket>
#include <QTimer>
#include <QAbstractSocket>

class QTimer;

/*
 * ChatSession 表示“一个已经接入的客户端”。
 *
 * 线程归属：ChatSession 和它内部的 QTcpSocket 都活在某个工作线程里，
 * 由 ChatWorker 创建，因此 socket 的读写全部发生在该工作线程，
 * 不会和服务器主线程的用户表操作互相踩到。
 *
 * 跨线程通信：主线程通过 deliver() 槽（队列连接）把要下发的数据丢进来，
 * 自己只做“入队 + 触发一次异步 flush”，绝不直接碰 socket。
 */
class ChatSession : public QObject
{
    Q_OBJECT

public:
    ChatSession(quint64 id, qint64 socketDescriptor, QObject *parent = nullptr);
    ~ChatSession() override;

    quint64 id() const { return m_id; }
    QString name() const { return m_name; }
    void setName(const QString &name) { m_name = name; }
    QString peer() const { return m_peer; }
    quint64 messageCount() const { return m_messageCount; }

    void start();

signals:
    void joined(quint64 id, const QString &name, const QString &peer);
    void chatReceived(quint64 id, const QString &text);
    void privateReceived(quint64 id, const QString &target, const QString &text);
    void listRequested(quint64 id);
    void sessionEnded(quint64 id, const QString &reason);
    void logLine(const QString &line);

public slots:
    void deliver(quint64 targetId, const QByteArray &data);
    void closeWithReason(const QString &reason);

private slots:
    void onReadyRead();
    void onDisconnected();
    void onSocketError(QAbstractSocket::SocketError error);
    void flushQueue();
    void checkAlive();

private:
    void handlePacket(const QJsonObject &obj);
    void enqueue(const QByteArray &data);
    void writeLog(const QString &text);

    QTcpSocket *m_socket = nullptr;
    QTimer *m_flushTimer = nullptr;
    QTimer *m_idleTimer = nullptr;

    quint64 m_id;
    qint64 m_descriptor;
    QString m_name;
    QString m_peer;
    QByteArray m_buffer;
    QList<QByteArray> m_pending;

    bool m_closing = false;
    qint64 m_lastActive = 0;
    quint64 m_messageCount = 0;
};

#endif // CHATSESSION_H
