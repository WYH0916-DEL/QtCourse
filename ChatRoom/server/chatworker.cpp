#include "chatworker.h"

#include <QDebug>
#include <QThread>

ChatWorker::ChatWorker(int index, QObject *parent)
    : QObject(parent)
    , m_index(index)
{
}

void ChatWorker::startSession(quint64 id, qint64 socketDescriptor)
{
    // 这里已经处在工作线程中，new 出来的 session 属于当前线程
    ChatSession *session = new ChatSession(id, socketDescriptor);

    connect(session, &ChatSession::joined, this, &ChatWorker::joined);
    connect(session, &ChatSession::chatReceived, this, &ChatWorker::chatReceived);
    connect(session, &ChatSession::privateReceived, this, &ChatWorker::privateReceived);
    connect(session, &ChatSession::listRequested, this, &ChatWorker::listRequested);
    connect(session, &ChatSession::logLine, this, &ChatWorker::logLine);
    connect(session, &ChatSession::sessionEnded, this, &ChatWorker::onSessionEnded);

    m_sessions.insert(id, session);
    m_count.ref();
    session->start();
}

void ChatWorker::sendPacket(quint64 id, const QByteArray &data)
{
    ChatSession *session = m_sessions.value(id, nullptr);
    if (session)
        session->deliver(id, data);
}

void ChatWorker::broadcastPacket(const QByteArray &data)
{
    for (ChatSession *session : qAsConst(m_sessions))
        session->deliver(session->id(), data);
}

void ChatWorker::shutdownAll(const QString &reason)
{
    const QList<ChatSession *> snapshot = m_sessions.values();
    for (ChatSession *session : snapshot)
        session->closeWithReason(reason);
}

void ChatWorker::onSessionEnded(quint64 id, const QString &reason)
{
    if (!m_sessions.contains(id))
        return;

    m_sessions.remove(id);
    m_count.deref();
    emit sessionEnded(id, reason);
    emit logLine(QStringLiteral("工作线程 %1 剩余会话 %2 个")
                     .arg(m_index)
                     .arg(m_count.loadAcquire()));
}
