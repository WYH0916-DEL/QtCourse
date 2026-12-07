#ifndef CHATWORKER_H
#define CHATWORKER_H

#include "chatsession.h"

#include <QAtomicInt>
#include <QHash>
#include <QObject>
#include <QString>

/*
 * ChatWorker 是线程池里的一个“工人”：
 * 固定数量的 QThread + 每个线程里一个 ChatWorker，构成了本实验使用的线程池。
 *
 * 线程承担的任务：持有本线程负责的所有 ChatSession，完成 socket 读写、
 * JSON 解析和序列化；线程池按“当前负载最少”原则给新连接分配工作线程。
 */
class ChatWorker : public QObject
{
    Q_OBJECT

public:
    explicit ChatWorker(int index, QObject *parent = nullptr);

    int index() const { return m_index; }
    // 主线程也会调，所以用原子计数，避免直接读 m_sessions.size() 产生竞争
    int sessionCount() const { return m_count.loadAcquire(); }

public slots:
    void startSession(quint64 id, qint64 socketDescriptor);
    void sendPacket(quint64 id, const QByteArray &data);
    void broadcastPacket(const QByteArray &data);
    void shutdownAll(const QString &reason);

signals:
    void joined(quint64 id, const QString &name, const QString &peer);
    void chatReceived(quint64 id, const QString &text);
    void privateReceived(quint64 id, const QString &target, const QString &text);
    void listRequested(quint64 id);
    void sessionEnded(quint64 id, const QString &reason);
    void logLine(const QString &line);

private slots:
    void onSessionEnded(quint64 id, const QString &reason);

private:
    int m_index;
    QAtomicInt m_count;
    QHash<quint64, ChatSession *> m_sessions;
};

#endif // CHATWORKER_H
