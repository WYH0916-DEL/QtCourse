#ifndef SERVERWINDOW_H
#define SERVERWINDOW_H

#include <QWidget>

class ChatServer;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

class ServerWindow : public QWidget
{
    Q_OBJECT

public:
    explicit ServerWindow(QWidget *parent = nullptr);

    void autoStart(quint16 port, int threads);

private slots:
    void onStartStopClicked();
    void onAnnounceClicked();
    void onStatusChanged(bool running, const QString &text);
    void onStatsChanged(int online, quint64 served, quint64 broadcasts);
    void refreshTable();

private:
    void buildUi();
    void appendLog(const QString &line);

    ChatServer *m_server = nullptr;

    QSpinBox *m_portBox = nullptr;
    QSpinBox *m_threadBox = nullptr;
    QPushButton *m_startButton = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_onlineLabel = nullptr;
    QLabel *m_statsLabel = nullptr;
    QTableWidget *m_table = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    QLineEdit *m_announceEdit = nullptr;
};

#endif // SERVERWINDOW_H
