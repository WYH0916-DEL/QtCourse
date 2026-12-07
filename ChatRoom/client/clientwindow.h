#ifndef CLIENTWINDOW_H
#define CLIENTWINDOW_H

#include <QWidget>

class ChatClient;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSpinBox;
class QTextBrowser;

class ClientWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ClientWindow(QWidget *parent = nullptr);

    void presetServer(const QString &host, quint16 port, const QString &nick);

    // 演示/自测用：窗口显示后自动发起连接
    void autoConnect();

private slots:
    void onConnectClicked();
    void onSendClicked();
    void onConnected(const QString &server);
    void onConnectFailed(const QString &reason);
    void onConnectionLost(const QString &reason);
    void onSelfNameChanged(const QString &name);
    void onUserListUpdated(const QStringList &users);
    void onChatMessage(const QString &from, const QString &text, const QString &time,
                       bool isPrivate, bool toMe);
    void onSystemMessage(const QString &text);
    void onUserDoubleClicked(QListWidgetItem *item);
    void clearPrivateTarget();

private:
    void buildUi();
    void setConnectedState(bool connected);
    void appendBlock(const QString &html, Qt::Alignment align);
    void appendOwnPrivate(const QString &to, const QString &text);
    void appendSystem(const QString &text);
    QString colorFor(const QString &name) const;

    ChatClient *m_client = nullptr;

    QLineEdit *m_hostEdit = nullptr;
    QSpinBox *m_portBox = nullptr;
    QLineEdit *m_nickEdit = nullptr;
    QPushButton *m_connectButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_tipLabel = nullptr;

    QListWidget *m_userList = nullptr;
    QLabel *m_userCountLabel = nullptr;

    QTextBrowser *m_chatView = nullptr;
    QLabel *m_targetLabel = nullptr;
    QPushButton *m_cancelPrivateButton = nullptr;
    QLineEdit *m_inputEdit = nullptr;
    QPushButton *m_sendButton = nullptr;

    QString m_privateTarget;
};

#endif // CLIENTWINDOW_H
