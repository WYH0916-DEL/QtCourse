#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <QByteArray>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

/*
 * 客户端与服务器之间的通信协议
 * ------------------------------------------------
 * 采用 TCP + JSON 行协议：每条消息是一个紧凑的 JSON 对象，
 * 以 '\n' 结尾。这样既可以利用 TCP 的流式传输，又不需要自己
 * 设计二进制协议，调试时用 telnet 也能直接看懂。
 *
 * 所有字段定义集中在这里，服务器和客户端共用，避免两边写错。
 */
namespace proto {

const quint16 kDefaultPort = 8888;

const int kMaxNameLength = 16;      // 昵称最大长度
const int kMaxTextLength = 800;     // 单条聊天内容最大长度
const int kMaxClients = 200;        // 信号量控制的并发上限

const int kHeartbeatInterval = 5000;   // 客户端发心跳的间隔 ms
const int kClientTimeout = 15000;      // 服务端多久收不到数据就判定客户端失联
const int kServerTimeout = 15000;      // 客户端多久收不到数据就判定服务端失联
const int kConnectTimeout = 6000;      // 客户端连接超时

const qint64 kMaxPendingBytes = 256 * 1024;  // 发送缓冲区高水位
const int kMaxQueueDepth = 2000;             // 单个会话待发队列上限
const int kMaxLineLength = 64 * 1024;        // 单行 JSON 的最大长度

inline QString nowTime()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
}

// 把 JSON 对象序列化成一行，末尾补上分隔符
inline QByteArray pack(const QJsonObject &obj)
{
    return QJsonDocument(obj).toJson(QJsonDocument::Compact) + '\n';
}

// 解析一行文本，失败返回 false（由调用方决定是记录日志还是直接丢弃）
inline bool unpack(const QByteArray &line, QJsonObject *out)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    *out = doc.object();
    return true;
}

inline QJsonObject make(const QString &type)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("type"), type);
    return obj;
}

} // namespace proto

#endif // PROTOCOL_H
