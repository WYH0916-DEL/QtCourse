#include "clientwindow.h"

#include "chatclient.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

static const char *kStyle = R"(
QWidget#root { background: #f2f3f5; }
QLabel#title { font-size: 20px; font-weight: 600; color: #1d1d1f; }
QLabel#subtitle { color: #86868b; font-size: 12px; }
QLabel#section { color: #6e6e73; font-size: 12px; font-weight: 600; }
QWidget#card { background: #ffffff; border: 1px solid #e5e5ea; border-radius: 10px; }
QLabel#pill { border-radius: 9px; padding: 2px 12px; font-size: 12px; }
QPushButton { background: #ffffff; border: 1px solid #d2d2d7; border-radius: 6px; padding: 6px 14px; color: #1d1d1f; }
QPushButton:hover { background: #f5f5f7; }
QPushButton#primary { background: #0a84ff; border: 1px solid #0a84ff; color: #ffffff; font-weight: 600; }
QPushButton#primary:hover { background: #0071e3; }
QPushButton#danger { background: #ff453a; border: 1px solid #ff453a; color: #ffffff; font-weight: 600; }
QPushButton#danger:hover { background: #e03a30; }
QPushButton#link { border: none; background: transparent; color: #0a84ff; padding: 2px 6px; }
QLineEdit, QSpinBox { border: 1px solid #d2d2d7; border-radius: 6px; padding: 5px 8px; background: #ffffff; }
QLineEdit#chatInput { padding: 8px 10px; font-size: 13px; }
QListWidget { border: none; background: transparent; }
QListWidget::item { padding: 6px 8px; border-radius: 6px; }
QListWidget::item:selected { background: #e8f1ff; color: #0a84ff; }
QTextBrowser { border: none; background: #ffffff; padding: 6px; }
)";

ClientWindow::ClientWindow(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("root"));
    setWindowTitle(QStringLiteral("多用户聊天室 - 客户端"));
    resize(980, 660);
    setStyleSheet(QString::fromUtf8(kStyle));

    m_client = new ChatClient(this);
    connect(m_client, &ChatClient::connectedToServer, this, &ClientWindow::onConnected);
    connect(m_client, &ChatClient::connectFailed, this, &ClientWindow::onConnectFailed);
    connect(m_client, &ChatClient::connectionLost, this, &ClientWindow::onConnectionLost);
    connect(m_client, &ChatClient::selfNameChanged, this, &ClientWindow::onSelfNameChanged);
    connect(m_client, &ChatClient::userListUpdated, this, &ClientWindow::onUserListUpdated);
    connect(m_client, &ChatClient::chatMessage, this, &ClientWindow::onChatMessage);
    connect(m_client, &ChatClient::systemMessage, this, &ClientWindow::onSystemMessage);

    buildUi();
    setConnectedState(false);

    QSettings settings(QStringLiteral("Dgut"), QStringLiteral("chatroom-client"));
    m_hostEdit->setText(settings.value(QStringLiteral("host"), QStringLiteral("127.0.0.1")).toString());
    m_nickEdit->setText(settings.value(QStringLiteral("nick")).toString());
}

void ClientWindow::buildUi()
{
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 10);
    root->setSpacing(10);

    QHBoxLayout *header = new QHBoxLayout;
    QVBoxLayout *titleBox = new QVBoxLayout;
    QLabel *title = new QLabel(QStringLiteral("多用户聊天室"), this);
    title->setObjectName(QStringLiteral("title"));
    QLabel *subtitle = new QLabel(QStringLiteral("Qt 5.12  |  QTcpSocket  |  TCP + JSON 行协议"), this);
    subtitle->setObjectName(QStringLiteral("subtitle"));
    titleBox->addWidget(title);
    titleBox->addWidget(subtitle);
    titleBox->setSpacing(2);
    header->addLayout(titleBox);
    header->addStretch();

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("pill"));
    header->addWidget(m_statusLabel, 0, Qt::AlignVCenter);
    root->addLayout(header);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // ---------------- 左侧：连接 + 用户列表 ----------------
    QWidget *sideCard = new QWidget(splitter);
    sideCard->setObjectName(QStringLiteral("card"));
    sideCard->setMinimumWidth(250);
    sideCard->setMaximumWidth(300);
    QVBoxLayout *side = new QVBoxLayout(sideCard);
    side->setContentsMargins(14, 14, 14, 14);
    side->setSpacing(8);

    QLabel *connTitle = new QLabel(QStringLiteral("连接设置"), sideCard);
    connTitle->setObjectName(QStringLiteral("section"));
    side->addWidget(connTitle);

    side->addWidget(new QLabel(QStringLiteral("服务器地址"), sideCard));
    m_hostEdit = new QLineEdit(sideCard);
    m_hostEdit->setText(QStringLiteral("127.0.0.1"));
    side->addWidget(m_hostEdit);

    side->addWidget(new QLabel(QStringLiteral("端口"), sideCard));
    m_portBox = new QSpinBox(sideCard);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(proto::kDefaultPort);
    side->addWidget(m_portBox);

    side->addWidget(new QLabel(QStringLiteral("昵称"), sideCard));
    m_nickEdit = new QLineEdit(sideCard);
    m_nickEdit->setPlaceholderText(QStringLiteral("最多 16 个字符"));
    m_nickEdit->setMaxLength(16);
    side->addWidget(m_nickEdit);

    m_connectButton = new QPushButton(QStringLiteral("连接服务器"), sideCard);
    m_connectButton->setObjectName(QStringLiteral("primary"));
    connect(m_connectButton, &QPushButton::clicked, this, &ClientWindow::onConnectClicked);
    side->addWidget(m_connectButton);

    m_tipLabel = new QLabel(QStringLiteral("双击右侧的用户名可以发起私聊"), sideCard);
    m_tipLabel->setWordWrap(true);
    m_tipLabel->setStyleSheet(QStringLiteral("color:#86868b;font-size:11px;"));
    side->addWidget(m_tipLabel);

    QFrame *line = new QFrame(sideCard);
    line->setFrameShape(QFrame::HLine);
    line->setStyleSheet(QStringLiteral("color:#e5e5ea;"));
    side->addWidget(line);

    m_userCountLabel = new QLabel(QStringLiteral("在线用户 (0)"), sideCard);
    m_userCountLabel->setObjectName(QStringLiteral("section"));
    side->addWidget(m_userCountLabel);

    m_userList = new QListWidget(sideCard);
    connect(m_userList, &QListWidget::itemDoubleClicked, this, &ClientWindow::onUserDoubleClicked);
    side->addWidget(m_userList, 1);
    splitter->addWidget(sideCard);

    // ---------------- 右侧：聊天区 ----------------
    QWidget *chatCard = new QWidget(splitter);
    chatCard->setObjectName(QStringLiteral("card"));
    QVBoxLayout *chatLayout = new QVBoxLayout(chatCard);
    chatLayout->setContentsMargins(14, 12, 14, 12);
    chatLayout->setSpacing(8);

    m_chatView = new QTextBrowser(chatCard);
    m_chatView->document()->setMaximumBlockCount(4000);   // 长时间运行也不会越用越卡
    m_chatView->setOpenExternalLinks(false);
    chatLayout->addWidget(m_chatView, 1);

    QHBoxLayout *targetRow = new QHBoxLayout;
    m_targetLabel = new QLabel(QStringLiteral("发送给：所有人"), chatCard);
    m_targetLabel->setStyleSheet(QStringLiteral("color:#6e6e73;font-size:12px;"));
    targetRow->addWidget(m_targetLabel);
    targetRow->addStretch();
    m_cancelPrivateButton = new QPushButton(QStringLiteral("取消私聊"), chatCard);
    m_cancelPrivateButton->setObjectName(QStringLiteral("link"));
    connect(m_cancelPrivateButton, &QPushButton::clicked, this, &ClientWindow::clearPrivateTarget);
    targetRow->addWidget(m_cancelPrivateButton);
    chatLayout->addLayout(targetRow);

    QHBoxLayout *inputRow = new QHBoxLayout;
    m_inputEdit = new QLineEdit(chatCard);
    m_inputEdit->setObjectName(QStringLiteral("chatInput"));
    m_inputEdit->setPlaceholderText(QStringLiteral("输入消息，回车发送"));
    connect(m_inputEdit, &QLineEdit::returnPressed, this, &ClientWindow::onSendClicked);
    inputRow->addWidget(m_inputEdit, 1);

    m_sendButton = new QPushButton(QStringLiteral("发送"), chatCard);
    m_sendButton->setObjectName(QStringLiteral("primary"));
    m_sendButton->setMinimumWidth(84);
    connect(m_sendButton, &QPushButton::clicked, this, &ClientWindow::onSendClicked);
    inputRow->addWidget(m_sendButton);
    chatLayout->addLayout(inputRow);

    splitter->addWidget(chatCard);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    clearPrivateTarget();   // 初始状态没有私聊对象，先把这个按钮藏起来
}

void ClientWindow::presetServer(const QString &host, quint16 port, const QString &nick)
{
    m_hostEdit->setText(host);
    m_portBox->setValue(port);
    m_nickEdit->setText(nick);
}

void ClientWindow::autoConnect()
{
    QTimer::singleShot(300, this, &ClientWindow::onConnectClicked);
}

void ClientWindow::onConnectClicked()
{
    if (m_client->isConnected()) {
        m_client->disconnectFromServer();
        setConnectedState(false);
        appendSystem(QStringLiteral("已主动断开与服务器的连接"));
        return;
    }

    const QString host = m_hostEdit->text().trimmed();
    const QString nick = m_nickEdit->text().trimmed();

    if (host.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请填写服务器地址"));
        return;
    }
    if (nick.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("提示"), QStringLiteral("请先给自己起个昵称"));
        m_nickEdit->setFocus();
        return;
    }

    m_connectButton->setEnabled(false);
    m_connectButton->setText(QStringLiteral("连接中…"));
    m_statusLabel->setText(QStringLiteral("连接中"));
    m_statusLabel->setStyleSheet(QStringLiteral("background:#fff4e5;color:#b26a00;border-radius:9px;padding:2px 12px;font-size:12px;"));

    QSettings settings(QStringLiteral("Dgut"), QStringLiteral("chatroom-client"));
    settings.setValue(QStringLiteral("host"), host);
    settings.setValue(QStringLiteral("nick"), nick);

    m_client->connectToServer(host, static_cast<quint16>(m_portBox->value()), nick);
}

void ClientWindow::onConnected(const QString &server)
{
    setConnectedState(true);
    appendSystem(QStringLiteral("已连接到聊天室服务器 %1").arg(server));
    m_inputEdit->setFocus();
}

void ClientWindow::onConnectFailed(const QString &reason)
{
    setConnectedState(false);
    m_client->disconnectFromServer();
    appendSystem(reason);
    QMessageBox::warning(this, QStringLiteral("连接失败"), reason);
}

void ClientWindow::onConnectionLost(const QString &reason)
{
    setConnectedState(false);
    m_userList->clear();
    m_userCountLabel->setText(QStringLiteral("在线用户 (0)"));
    clearPrivateTarget();
    appendSystem(QStringLiteral("%1，请重新连接").arg(reason));
}

void ClientWindow::onSelfNameChanged(const QString &name)
{
    setWindowTitle(QStringLiteral("多用户聊天室 - %1").arg(name));
    m_statusLabel->setText(QStringLiteral("已连接 · %1").arg(name));
    m_statusLabel->setStyleSheet(QStringLiteral("background:#e8f8ee;color:#0a7d33;border-radius:9px;padding:2px 12px;font-size:12px;"));
}

void ClientWindow::onUserListUpdated(const QStringList &users)
{
    m_userList->clear();
    for (const QString &name : users) {
        QListWidgetItem *item = new QListWidgetItem(name, m_userList);
        item->setForeground(QColor(colorFor(name)));
        if (name == m_client->selfName())
            item->setText(QStringLiteral("%1（我）").arg(name));
    }
    m_userCountLabel->setText(QStringLiteral("在线用户 (%1)").arg(users.size()));

    if (!m_privateTarget.isEmpty() && !users.contains(m_privateTarget))
        clearPrivateTarget();
}

void ClientWindow::onChatMessage(const QString &from, const QString &text, const QString &time,
                                 bool isPrivate, bool toMe)
{
    Q_UNUSED(toMe)

    QString safeText = text.toHtmlEscaped();
    safeText.replace(QLatin1String("\n"), QLatin1String("<br/>"));

    const QString tag = isPrivate
            ? QStringLiteral("<span style=\"background:#fff1f0;color:#c0392b;border-radius:4px;padding:0 4px;font-size:11px;\">私聊</span> ")
            : QString();

    const QString html = QStringLiteral(
                "<span style=\"color:#a1a1a6;font-size:11px;\">%1</span> "
                "<span style=\"color:%2;font-weight:600;\">%3</span> %4"
                "<br/><span style=\"color:#1d1d1f;font-size:13px;\">%5</span>")
            .arg(time, colorFor(from), from.toHtmlEscaped(), tag, safeText);

    appendBlock(html, Qt::AlignLeft);
}

void ClientWindow::onSystemMessage(const QString &text)
{
    appendSystem(text);
}

void ClientWindow::appendSystem(const QString &text)
{
    appendBlock(QStringLiteral("<span style=\"color:#8e8e93;font-size:12px;\">%1</span>")
                    .arg(text.toHtmlEscaped()),
                Qt::AlignHCenter);
}

void ClientWindow::onUserDoubleClicked(QListWidgetItem *item)
{
    if (!item || !m_client->isConnected())
        return;

    QString name = item->text();
    name.remove(QStringLiteral("（我）"));

    if (name == m_client->selfName()) {
        clearPrivateTarget();
        return;
    }

    m_privateTarget = name;
    m_targetLabel->setText(QStringLiteral("发送给：%1（私聊）").arg(name));
    m_targetLabel->setStyleSheet(QStringLiteral("color:#c0392b;font-size:12px;font-weight:600;"));
    m_cancelPrivateButton->setVisible(true);
    m_inputEdit->setPlaceholderText(QStringLiteral("私聊 %1，回车发送").arg(name));
}

void ClientWindow::clearPrivateTarget()
{
    m_privateTarget.clear();
    m_targetLabel->setText(QStringLiteral("发送给：所有人"));
    m_targetLabel->setStyleSheet(QStringLiteral("color:#6e6e73;font-size:12px;"));
    m_cancelPrivateButton->setVisible(false);
    m_inputEdit->setPlaceholderText(QStringLiteral("输入消息，回车发送"));
}

void ClientWindow::onSendClicked()
{
    const QString text = m_inputEdit->text().trimmed();
    if (text.isEmpty())
        return;

    if (!m_client->isConnected()) {
        appendSystem(QStringLiteral("尚未连接服务器，消息未发送"));
        return;
    }

    // 支持 “@昵称 内容” 直接发私聊，不用先去列表里选人
    if (text.startsWith(QLatin1Char('@'))) {
        const int space = text.indexOf(QLatin1Char(' '));
        if (space > 1) {
            const QString to = text.mid(1, space - 1).trimmed();
            const QString body = text.mid(space + 1).trimmed();
            if (!body.isEmpty() && to != m_client->selfName()) {
                m_client->sendPrivate(to, body);
                appendOwnPrivate(to, body);
                m_inputEdit->clear();
                m_inputEdit->setFocus();
                return;
            }
        }
    }

    if (m_privateTarget.isEmpty()) {
        m_client->sendChat(text);
        // 广播消息服务器会回显给所有人（包括自己），这里不再本地追加
    } else {
        m_client->sendPrivate(m_privateTarget, text);
        appendOwnPrivate(m_privateTarget, text);
    }

    m_inputEdit->clear();
    m_inputEdit->setFocus();
}

void ClientWindow::appendOwnPrivate(const QString &to, const QString &text)
{
    const QString html = QStringLiteral(
                "<span style=\"color:#a1a1a6;font-size:11px;\">%1</span> "
                "<span style=\"color:#c0392b;font-size:11px;background:#fff1f0;\">私聊 → %2</span>"
                "<br/><span style=\"color:#1d1d1f;font-size:13px;\">%3</span>")
            .arg(proto::nowTime(), to.toHtmlEscaped(), text.toHtmlEscaped());
    appendBlock(html, Qt::AlignRight);
}

void ClientWindow::setConnectedState(bool connected)
{
    m_connectButton->setEnabled(true);
    m_connectButton->setText(connected ? QStringLiteral("断开连接") : QStringLiteral("连接服务器"));
    m_connectButton->setObjectName(connected ? QStringLiteral("danger") : QStringLiteral("primary"));
    m_connectButton->style()->unpolish(m_connectButton);
    m_connectButton->style()->polish(m_connectButton);

    m_hostEdit->setEnabled(!connected);
    m_portBox->setEnabled(!connected);
    m_nickEdit->setEnabled(!connected);
    m_inputEdit->setEnabled(connected);
    m_sendButton->setEnabled(connected);
    m_userList->setEnabled(connected);

    if (!connected) {
        m_statusLabel->setText(QStringLiteral("未连接"));
        m_statusLabel->setStyleSheet(QStringLiteral("background:#f2f2f7;color:#6e6e73;border-radius:9px;padding:2px 12px;font-size:12px;"));
        if (!m_client->selfName().isEmpty())
            setWindowTitle(QStringLiteral("多用户聊天室 - 客户端"));
    }
}

void ClientWindow::appendBlock(const QString &html, Qt::Alignment align)
{
    m_chatView->append(html);     // append 会自动起一个新段落

    // append 之后单独把最后一段的对齐方式改掉：
    // 直接在 HTML 里写 text-align 会被上一段的段落格式带跑，实测不可靠
    QTextCursor cursor(m_chatView->document());
    cursor.movePosition(QTextCursor::End);
    QTextBlockFormat blockFormat;
    blockFormat.setAlignment(align);
    blockFormat.setTopMargin(8);
    blockFormat.setBottomMargin(8);
    blockFormat.setLeftMargin(2);
    blockFormat.setRightMargin(2);
    cursor.mergeBlockFormat(blockFormat);

    m_chatView->setTextCursor(cursor);
    m_chatView->ensureCursorVisible();
}

QString ClientWindow::colorFor(const QString &name) const
{
    static const QStringList colors = QStringList()
            << QStringLiteral("#0a84ff") << QStringLiteral("#c0392b") << QStringLiteral("#0a7d33")
            << QStringLiteral("#8e44ad") << QStringLiteral("#b26a00") << QStringLiteral("#00838f")
            << QStringLiteral("#d81b60");
    const int index = qAbs(qHash(name)) % colors.size();
    return colors.at(index);
}
