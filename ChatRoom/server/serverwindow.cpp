#include "serverwindow.h"

#include "chatserver.h"
#include "logger.h"

#include <QDateTime>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

static const char *kStyle = R"(
QWidget#root { background: #f2f3f5; }
QLabel#title { font-size: 20px; font-weight: 600; color: #1d1d1f; }
QLabel#subtitle { color: #86868b; font-size: 12px; }
QFrame#card, QWidget#card { background: #ffffff; border: 1px solid #e5e5ea; border-radius: 10px; }
QLabel#pill { border-radius: 9px; padding: 2px 12px; font-size: 12px; }
QPushButton { background: #ffffff; border: 1px solid #d2d2d7; border-radius: 6px; padding: 6px 16px; color: #1d1d1f; }
QPushButton:hover { background: #f5f5f7; }
QPushButton#primary { background: #0a84ff; border: 1px solid #0a84ff; color: #ffffff; font-weight: 600; }
QPushButton#primary:hover { background: #0071e3; }
QPushButton#danger { background: #ff453a; border: 1px solid #ff453a; color: #ffffff; font-weight: 600; }
QLineEdit, QSpinBox { border: 1px solid #d2d2d7; border-radius: 6px; padding: 5px 8px; background: #ffffff; }
QTableWidget { border: none; gridline-color: #f0f0f2; }
QHeaderView::section { background: #fafafa; border: none; border-bottom: 1px solid #e5e5ea; padding: 6px; color: #6e6e73; font-weight: 600; }
QPlainTextEdit { border: none; background: #1b1b1f; color: #d6d6db; font-family: Consolas, "Courier New", monospace; font-size: 12px; }
)";

ServerWindow::ServerWindow(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("root"));
    setWindowTitle(QStringLiteral("多用户聊天室 - 服务器"));
    resize(1000, 660);
    setStyleSheet(QString::fromUtf8(kStyle));

    m_server = new ChatServer(this);
    connect(m_server, &ChatServer::logLine, this, &ServerWindow::appendLog);
    connect(m_server, &ChatServer::clientsChanged, this, &ServerWindow::refreshTable);
    connect(m_server, &ChatServer::statusChanged, this, &ServerWindow::onStatusChanged);
    connect(m_server, &ChatServer::statsChanged, this, &ServerWindow::onStatsChanged);

    buildUi();
    onStatusChanged(false, QStringLiteral("服务未启动"));

    // 消息数变化很频繁，用定时刷新代替每条消息都重建表格
    QTimer *refreshTimer = new QTimer(this);
    refreshTimer->setInterval(1000);
    connect(refreshTimer, &QTimer::timeout, this, &ServerWindow::refreshTable);
    refreshTimer->start();
}

void ServerWindow::buildUi()
{
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 10);
    root->setSpacing(10);

    // ---- 标题栏 ----
    QHBoxLayout *header = new QHBoxLayout;
    QVBoxLayout *titleBox = new QVBoxLayout;
    QLabel *title = new QLabel(QStringLiteral("多用户聊天室 · 服务端"), this);
    title->setObjectName(QStringLiteral("title"));
    QLabel *subtitle = new QLabel(QStringLiteral("QTcpServer 监听  |  线程池 QThread + ChatWorker  |  JSON 行协议"), this);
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

    // ---- 控制区 ----
    QWidget *ctrlCard = new QWidget(this);
    ctrlCard->setObjectName(QStringLiteral("card"));
    QHBoxLayout *ctrl = new QHBoxLayout(ctrlCard);
    ctrl->setContentsMargins(14, 10, 14, 10);
    ctrl->setSpacing(8);

    ctrl->addWidget(new QLabel(QStringLiteral("端口"), this));
    m_portBox = new QSpinBox(this);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(proto::kDefaultPort);
    m_portBox->setFixedWidth(92);
    ctrl->addWidget(m_portBox);

    ctrl->addSpacing(8);
    ctrl->addWidget(new QLabel(QStringLiteral("工作线程"), this));
    m_threadBox = new QSpinBox(this);
    m_threadBox->setRange(1, 16);
    m_threadBox->setValue(4);
    m_threadBox->setFixedWidth(64);
    ctrl->addWidget(m_threadBox);

    m_startButton = new QPushButton(QStringLiteral("启动服务"), this);
    m_startButton->setObjectName(QStringLiteral("primary"));
    m_startButton->setMinimumWidth(104);
    connect(m_startButton, &QPushButton::clicked, this, &ServerWindow::onStartStopClicked);
    ctrl->addWidget(m_startButton);

    ctrl->addSpacing(16);
    m_onlineLabel = new QLabel(QStringLiteral("在线 0"), this);
    ctrl->addWidget(m_onlineLabel);

    m_statsLabel = new QLabel(QStringLiteral("累计服务 0  |  广播 0"), this);
    m_statsLabel->setStyleSheet(QStringLiteral("color:#6e6e73;"));
    ctrl->addWidget(m_statsLabel);

    root->addWidget(ctrlCard);

    // ---- 主体：左侧在线用户表 + 右侧日志 ----
    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    QWidget *tableCard = new QWidget(splitter);
    tableCard->setObjectName(QStringLiteral("card"));
    QVBoxLayout *tableLayout = new QVBoxLayout(tableCard);
    tableLayout->setContentsMargins(10, 10, 10, 10);
    QLabel *tableTitle = new QLabel(QStringLiteral("在线用户"), tableCard);
    tableTitle->setStyleSheet(QStringLiteral("font-weight:600;color:#1d1d1f;"));
    tableLayout->addWidget(tableTitle);

    m_table = new QTableWidget(tableCard);
    m_table->setColumnCount(4);
    m_table->setHorizontalHeaderLabels(QStringList() << QStringLiteral("用户名")
                                                     << QStringLiteral("地址")
                                                     << QStringLiteral("连接时间")
                                                     << QStringLiteral("消息数"));
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    tableLayout->addWidget(m_table);
    splitter->addWidget(tableCard);

    QWidget *logCard = new QWidget(splitter);
    logCard->setObjectName(QStringLiteral("card"));
    QVBoxLayout *logLayout = new QVBoxLayout(logCard);
    logLayout->setContentsMargins(10, 10, 10, 10);
    QLabel *logTitle = new QLabel(QStringLiteral("运行日志"), logCard);
    logTitle->setStyleSheet(QStringLiteral("font-weight:600;color:#1d1d1f;"));
    logLayout->addWidget(logTitle);

    m_logView = new QPlainTextEdit(logCard);
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_logView->setMaximumBlockCount(20000);
    logLayout->addWidget(m_logView);
    splitter->addWidget(logCard);

    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 5);
    root->addWidget(splitter, 1);

    // ---- 公告 ----
    QWidget *noticeCard = new QWidget(this);
    noticeCard->setObjectName(QStringLiteral("card"));
    QHBoxLayout *notice = new QHBoxLayout(noticeCard);
    notice->setContentsMargins(14, 8, 14, 8);
    notice->addWidget(new QLabel(QStringLiteral("群公告"), this));
    m_announceEdit = new QLineEdit(this);
    m_announceEdit->setPlaceholderText(QStringLiteral("输入要广播给所有客户端的公告内容"));
    connect(m_announceEdit, &QLineEdit::returnPressed, this, &ServerWindow::onAnnounceClicked);
    notice->addWidget(m_announceEdit, 1);
    QPushButton *announceButton = new QPushButton(QStringLiteral("广播公告"), this);
    connect(announceButton, &QPushButton::clicked, this, &ServerWindow::onAnnounceClicked);
    notice->addWidget(announceButton);
    root->addWidget(noticeCard);

    QLabel *foot = new QLabel(QStringLiteral("日志文件：%1").arg(Logger::instance().filePath()), this);
    foot->setStyleSheet(QStringLiteral("color:#86868b;font-size:11px;"));
    root->addWidget(foot);
}

void ServerWindow::autoStart(quint16 port, int threads)
{
    m_portBox->setValue(port);
    m_threadBox->setValue(threads);
    QTimer::singleShot(200, this, &ServerWindow::onStartStopClicked);
}

void ServerWindow::onStartStopClicked()
{
    if (m_server->isListening()) {
        m_server->stopServer();
        return;
    }

    const bool ok = m_server->startServer(static_cast<quint16>(m_portBox->value()), m_threadBox->value());
    if (!ok && m_statusLabel->text().isEmpty())
        appendLog(QStringLiteral("启动失败"));
}

void ServerWindow::onAnnounceClicked()
{
    const QString text = m_announceEdit->text();
    if (text.trimmed().isEmpty())
        return;
    if (!m_server->isListening()) {
        appendLog(QStringLiteral("服务未启动，公告未发送"));
        return;
    }
    m_server->announce(text);
    m_announceEdit->clear();
}

void ServerWindow::onStatusChanged(bool running, const QString &text)
{
    m_statusLabel->setText(text);
    if (running) {
        m_statusLabel->setStyleSheet(QStringLiteral("background:#e8f8ee;color:#0a7d33;border-radius:9px;padding:2px 12px;font-size:12px;"));
        m_startButton->setText(QStringLiteral("停止服务"));
        m_startButton->setObjectName(QStringLiteral("danger"));
    } else {
        m_statusLabel->setStyleSheet(QStringLiteral("background:#fdeceb;color:#c0392b;border-radius:9px;padding:2px 12px;font-size:12px;"));
        m_startButton->setText(QStringLiteral("启动服务"));
        m_startButton->setObjectName(QStringLiteral("primary"));
    }
    // 改 objectName 之后要重新套一次样式，否则按钮颜色不刷新
    m_startButton->style()->unpolish(m_startButton);
    m_startButton->style()->polish(m_startButton);

    m_portBox->setEnabled(!running);
    m_threadBox->setEnabled(!running);
}

void ServerWindow::onStatsChanged(int online, quint64 served, quint64 broadcasts)
{
    m_onlineLabel->setText(QStringLiteral("在线 %1").arg(online));
    m_statsLabel->setText(QStringLiteral("累计服务 %1  |  广播 %2").arg(served).arg(broadcasts));
}

void ServerWindow::refreshTable()
{
    const QList<QStringList> rows = m_server->clientTable();

    m_table->setUpdatesEnabled(false);
    m_table->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        for (int c = 0; c < rows.at(i).size() && c < 4; ++c) {
            QTableWidgetItem *item = m_table->item(i, c);
            if (!item) {
                item = new QTableWidgetItem;
                m_table->setItem(i, c, item);
            }
            item->setText(rows.at(i).at(c));
            if (c != 0)
                item->setTextAlignment(Qt::AlignCenter);
        }
    }
    m_table->setUpdatesEnabled(true);
}

void ServerWindow::appendLog(const QString &line)
{
    m_logView->appendPlainText(line);
    QScrollBar *bar = m_logView->verticalScrollBar();
    bar->setValue(bar->maximum());
}
