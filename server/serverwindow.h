#pragma once

#include <QFile>
#include <QHash>
#include <QMainWindow>
#include <QStringList>
#include <QThreadPool>
#include <QTcpServer>
#include <QTcpSocket>

#include "protocol.h"

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

// 服务器主窗口：监听、会话管理、线程池解析、路由广播、日志与状态显示
class ServerWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit ServerWindow(QWidget *parent = nullptr);
    ~ServerWindow() override;

    // 由线程池任务通过 QueuedConnection 回调（始终在 GUI 线程执行）
    void handleParsedLine(const QString &sessionId, const QJsonObject &obj, const QString &error);
    bool startListening(quint16 port);
    void setPort(quint16 port);
    void setLogFile(const QString &path);

private slots:
    void onStartStopClicked();
    void onNewConnection();

private:
    struct ClientSession {
        QString id;            // 会话编号 C1、C2 ...
        QString name;          // 登录后的昵称
        QString peer;          // 对端地址:端口
        QTcpSocket *socket = nullptr;
        QByteArray buffer;     // 未成帧的残留字节
        QStringList pendingLines; // 已分帧、等待线程池解析的消息（保证单连接内有序）
        bool processing = false;  // 该连接当前是否有解析任务在执行
        bool loggedIn = false;
        bool closing = false;  // 停服时标记，避免断开回调再广播
    };

    // --- 连接与帧处理 ---
    void onSocketReadyRead(const QString &sid);
    void onSocketDisconnected(const QString &sid);
    void onSocketError(const QString &sid, QAbstractSocket::SocketError err);
    void pumpSession(ClientSession *s);
    void destroySession(const QString &sid);

    // --- 业务处理（均在 GUI 线程） ---
    void processLine(ClientSession *s, const QJsonObject &obj);
    void processLogin(ClientSession *s, const QJsonObject &obj);
    void handleChat(ClientSession *s, const QJsonObject &obj);
    void handlePrivate(ClientSession *s, const QJsonObject &obj);
    void sendTo(ClientSession *s, const QJsonObject &obj);
    void broadcast(const QJsonObject &obj, const QString &excludeId = QString());
    void broadcastSystem(const QString &text);
    void broadcastUserList();
    QStringList onlineNames() const;
    void stopServer();
    void refreshUiState();

    // --- 界面 ---
    void logLine(const QString &text, const QString &color = QString());
    void updateStats();

    static QString sanitizeName(const QString &raw, bool *ok);

    QTcpServer *m_server = nullptr;
    QThreadPool *m_pool = nullptr;
    QFile m_logFile;
    QHash<QString, ClientSession *> m_sessions; // sid -> session
    QHash<QString, QString> m_nameToId;         // 昵称 -> sid（保证唯一）
    QList<QTcpSocket *> m_drainingSockets;      // 停服时正在优雅关闭的套接字
    int m_nextConnId = 1;
    int m_broadcastCount = 0;
    int m_privateCount = 0;
    int m_joinCount = 0;

    QSpinBox *m_portBox = nullptr;
    QPushButton *m_startBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_poolLabel = nullptr;
    QLabel *m_userCountLabel = nullptr;
    QListWidget *m_userList = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    QLabel *m_statLabel = nullptr;
};
