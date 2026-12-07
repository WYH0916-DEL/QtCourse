#include "logger.h"
#include "serverwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFont>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("chatroom-server"));
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("多用户聊天室服务端"));
    parser.addHelpOption();
    QCommandLineOption portOption(QStringList() << QStringLiteral("p") << QStringLiteral("port"),
                                  QStringLiteral("监听端口"), QStringLiteral("port"), QStringLiteral("8888"));
    QCommandLineOption threadOption(QStringList() << QStringLiteral("t") << QStringLiteral("threads"),
                                    QStringLiteral("工作线程数"), QStringLiteral("n"), QStringLiteral("4"));
    QCommandLineOption autoOption(QStringLiteral("autostart"), QStringLiteral("启动后自动监听"));
    QCommandLineOption logOption(QStringLiteral("logdir"), QStringLiteral("日志目录"), QStringLiteral("dir"));
    parser.addOption(portOption);
    parser.addOption(threadOption);
    parser.addOption(autoOption);
    parser.addOption(logOption);
    parser.process(app);

    QString logDir = parser.value(logOption);
    if (logDir.isEmpty())
        logDir = QDir(QCoreApplication::applicationDirPath()).absoluteFilePath(QStringLiteral("logs"));
    Logger::instance().init(logDir);

    ServerWindow window;
    window.show();

    if (parser.isSet(autoOption))
        window.autoStart(static_cast<quint16>(parser.value(portOption).toUInt()),
                         parser.value(threadOption).toInt());

    return app.exec();
}
