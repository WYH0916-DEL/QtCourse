#include "logger.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QMutexLocker>

Logger &Logger::instance()
{
    static Logger logger;
    return logger;
}

void Logger::init(const QString &dir)
{
    QMutexLocker locker(&m_mutex);

    QDir().mkpath(dir);
    const QString name = QStringLiteral("server_%1.log")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
    m_path = QDir(dir).absoluteFilePath(name);

    m_file.setFileName(m_path);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        qWarning() << "无法打开日志文件:" << m_path;
        return;
    }

    const QString header = QStringLiteral("========== chatroom server log ==========");
    m_file.write((header + QLatin1Char('\n')).toUtf8());
    m_file.flush();
}

void Logger::write(const QString &line)
{
    const QString stamped = QStringLiteral("[%1] %2")
                                .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")))
                                .arg(line);

    QMutexLocker locker(&m_mutex);
    if (m_file.isOpen()) {
        m_file.write(stamped.toUtf8());
        m_file.write("\n");
        m_file.flush();      // 崩溃时也能留下最后几行
    }
}
