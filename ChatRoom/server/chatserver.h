#ifndef CHATSERVER_H
#define CHATSERVER_H

#include "chatworker.h"
#include "protocol.h"

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QSemaphore>
#include <QStringList>
#include <QTcpServer>

class QThread;

/*
 * ChatServer：只跑在主线程。
 *
 * 它负责：
 *   1. 监听端口、接收新连接（incomingConnection 里只拿 socketDescriptor，
 *      不创建 QTcpSocket，避免 socket 落到主线程）；
 *   2. 维护“在线用户表”，用 QMutex 保护；
 *   3. 统一做广播/私聊路由，保证一条消息只分发一次；
 *   4. 通过 QSemaphore 限制最大并发连接数。
 */
class ChatServer : public QTcpServer
{
    Q_OBJECT

public:
    struct ClientInfo {
        QString name;
        QString peer;
        QDateTime since;
        quint64 messages = 0;
    };

    explicit ChatServer(QObject *parent = nullptr);
    ~ChatServer() override;

    bool startServer(quint16 port, int threadCount);
    void stopServer();

    int onlineCount() const;
    int workerCount() const { return m_workers.size(); }
    QList<QStringList> clientTable() const;

    // 服务端手动广播一条公告
    void announce(const QString &text);

signals:
    void logLine(const QString &line);
    void clientsChanged();
    void statusChanged(bool running, const QString &text);
    void statsChanged(int online, quint64 served, quint64 broadcasts);

    // 下行数据统一走这两个信号（队列连接），由工作线程真正写 socket
    void packetFor(quint64 id, const QByteArray &data);
    void broadcastPacket(const QByteArray &data);

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private slots:
    void onWorkerJoined(quint64 id, const QString &name, const QString &peer);
    void onWorkerChat(quint64 id, const QString &text);
    void onWorkerPrivate(quint64 id, const QString &target, const QString &text);
    void onWorkerList(quint64 id);
    void onWorkerEnded(quint64 id, const QString &reason);

private:
    void log(const QString &text);
    void broadcastJson(const QJsonObject &obj);
    void sendTo(quint64 id, const QJsonObject &obj);
    void broadcastUserList();
    void sendError(quint64 id, const QString &text);
    QStringList onlineNames() const;
    QString uniqueName(const QString &base) const;
    ChatWorker *pickWorker() const;
    void destroyWorkers();

    QList<QThread *> m_threads;
    QList<ChatWorker *> m_workers;

    mutable QMutex m_mutex;
    QHash<quint64, ClientInfo> m_clients;
    QSemaphore m_slots;

    quint64 m_nextId = 1;
    quint64 m_totalServed = 0;
    quint64 m_broadcastCount = 0;
};

#endif // CHATSERVER_H
