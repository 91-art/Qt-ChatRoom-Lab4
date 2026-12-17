#pragma once

#include <QJsonObject>
#include <QMainWindow>
#include <QStringList>
#include <QTcpSocket>

#include "protocol.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSpinBox;
class QTextBrowser;

// 客户端主窗口：连接/登录、聊天显示、在线用户列表、广播与私聊
class ClientWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit ClientWindow(QWidget *parent = nullptr);
    ~ClientWindow() override;

    void setNickname(const QString &name);
    void setHostPort(const QString &host, quint16 port);
    void autoConnect();

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onConnectClicked();
    void onDisconnectClicked();
    void onSendClicked();
    void onSocketConnected();
    void onSocketDisconnected();
    void onSocketError(QAbstractSocket::SocketError err);
    void onSocketReadyRead();
    void onUserItemDoubleClicked(QListWidgetItem *item);
    void updateComposeHint();

private:
    void setStatus(const QString &text, const QString &bg, const QString &fg);
    void appendChatLine(const QString &time, const QString &speaker, const QString &text,
                        const QString &speakerColor, bool privateTag = false, bool italic = false);
    void appendSystem(const QString &text, const QString &color = QStringLiteral("#6b7280"));
    void appendError(const QString &text);
    void sendJson(const QJsonObject &obj);
    void handleServerMessage(const QJsonObject &obj);
    void refreshUserPanel(const QStringList &users);
    void rebuildTargetCombo(const QStringList &users);
    void resetUiAfterClose(const QString &statusText, const QString &bg, const QString &fg);

    QTcpSocket *m_socket = nullptr;
    QByteArray m_buffer;
    bool m_loggedIn = false;
    bool m_serverShutdown = false;
    bool m_userClosing = false;
    QString m_name;
    QString m_host = QStringLiteral("127.0.0.1");
    quint16 m_port = proto::kDefaultPort;
    QString m_closeStatus; // 登录被拒等“客户端主动断开”时保留的原因

    // 连接栏
    QLineEdit *m_hostEdit = nullptr;
    QSpinBox *m_portBox = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QPushButton *m_disconnectBtn = nullptr;
    QLabel *m_statusLabel = nullptr;

    // 聊天区 + 用户列表
    QTextBrowser *m_chatView = nullptr;
    QListWidget *m_userList = nullptr;
    QLabel *m_userCountLabel = nullptr;

    // 发送区
    QComboBox *m_targetCombo = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_sendBtn = nullptr;
};
