#include "clientwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFont>

int main(int argc, char *argv[])
{
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("chatroom-client"));
    app.setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 9));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("多用户聊天室客户端"));
    parser.addHelpOption();
    QCommandLineOption hostOption(QStringLiteral("host"), QStringLiteral("服务器地址"), QStringLiteral("host"), QStringLiteral("127.0.0.1"));
    QCommandLineOption portOption(QStringList() << QStringLiteral("p") << QStringLiteral("port"),
                                  QStringLiteral("服务器端口"), QStringLiteral("port"), QStringLiteral("8888"));
    QCommandLineOption nickOption(QStringLiteral("nick"), QStringLiteral("预填昵称"), QStringLiteral("name"));
    QCommandLineOption autoOption(QStringLiteral("autoconnect"), QStringLiteral("启动后自动连接（演示用）"));
    parser.addOption(hostOption);
    parser.addOption(portOption);
    parser.addOption(nickOption);
    parser.addOption(autoOption);
    parser.process(app);

    ClientWindow window;
    if (parser.isSet(nickOption))
        window.presetServer(parser.value(hostOption),
                            static_cast<quint16>(parser.value(portOption).toUInt()),
                            parser.value(nickOption));
    window.show();

    if (parser.isSet(autoOption))
        window.autoConnect();

    return app.exec();
}
