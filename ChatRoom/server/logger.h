#ifndef LOGGER_H
#define LOGGER_H

#include <QFile>
#include <QMutex>
#include <QString>

/*
 * 极简日志器：服务器运行时的关键事件同时写进界面日志窗口和磁盘文件，
 * 实验报告里的“服务器日志”就是从 logs/ 目录下的文件里取的。
 */
class Logger
{
public:
    static Logger &instance();

    void init(const QString &dir);
    void write(const QString &line);
    QString filePath() const { return m_path; }

private:
    Logger() {}
    Q_DISABLE_COPY(Logger)

    mutable QMutex m_mutex;
    QFile m_file;
    QString m_path;
};

#define SLOG(text) Logger::instance().write(text)

#endif // LOGGER_H
