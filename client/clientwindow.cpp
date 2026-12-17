#include "clientwindow.h"
#include "protocol.h"

#include <QAbstractSocket>
#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QFont>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QWidget>

namespace {

QStringList usersFromJson(const QJsonObject &obj)
{
    QStringList users;
    const QJsonArray arr = obj.value(QStringLiteral("users")).toArray();
    for (const QJsonValue &v : arr) {
        const QString name = v.toString();
        if (!name.isEmpty())
            users.append(name);
    }
    return users;
}

} // namespace

ClientWindow::ClientWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("多线程聊天室 · 客户端"));
    resize(540, 640);
    setMinimumSize(460, 500);

    m_socket = new QTcpSocket(this);
    connect(m_socket, &QTcpSocket::connected, this, &ClientWindow::onSocketConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &ClientWindow::onSocketDisconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &ClientWindow::onSocketReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &ClientWindow::onSocketError);

    // ---------------- 界面搭建 ----------------
    auto *central = new QWidget(this);
    central->setObjectName("central");
    setCentralWidget(central);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(8);

    // 标题 + 状态
    auto *head = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("多线程聊天室"), central);
    title->setObjectName("appTitle");
    head->addWidget(title);
    head->addStretch();
    m_statusLabel = new QLabel(central);
    m_statusLabel->setObjectName("statusLabel");
    head->addWidget(m_statusLabel, 0, Qt::AlignVCenter);
    root->addLayout(head);

    // 连接卡片
    auto *connCard = new QWidget(central);
    connCard->setObjectName("card");
    auto *connLayout = new QVBoxLayout(connCard);
    connLayout->setContentsMargins(12, 10, 12, 10);
    connLayout->setSpacing(8);

    auto *row1 = new QHBoxLayout();
    row1->setSpacing(6);
    row1->addWidget(new QLabel(QStringLiteral("服务器"), connCard));
    m_hostEdit = new QLineEdit(QStringLiteral("127.0.0.1"), connCard);
    m_hostEdit->setFixedWidth(112);
    row1->addWidget(m_hostEdit);
    row1->addWidget(new QLabel(QStringLiteral("端口"), connCard));
    m_portBox = new QSpinBox(connCard);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(proto::kDefaultPort);
    m_portBox->setFixedWidth(82);
    row1->addWidget(m_portBox);
    row1->addWidget(new QLabel(QStringLiteral("昵称"), connCard));
    m_nameEdit = new QLineEdit(connCard);
    m_nameEdit->setMaxLength(proto::kMaxNameLength);
    m_nameEdit->setPlaceholderText(QStringLiteral("输入昵称"));
    row1->addWidget(m_nameEdit, 1);
    connLayout->addLayout(row1);

    auto *row2 = new QHBoxLayout();
    row2->setSpacing(8);
    m_connectBtn = new QPushButton(QStringLiteral("连接"), connCard);
    m_connectBtn->setObjectName("primaryBtn");
    m_connectBtn->setCursor(Qt::PointingHandCursor);
    m_disconnectBtn = new QPushButton(QStringLiteral("断开"), connCard);
    m_disconnectBtn->setObjectName("secondaryBtn");
    m_disconnectBtn->setCursor(Qt::PointingHandCursor);
    m_disconnectBtn->setEnabled(false);
    connect(m_connectBtn, &QPushButton::clicked, this, &ClientWindow::onConnectClicked);
    connect(m_disconnectBtn, &QPushButton::clicked, this, &ClientWindow::onDisconnectClicked);
    auto *connHint = new QLabel(QStringLiteral("点击连接后由服务器校验昵称唯一性"), connCard);
    connHint->setObjectName("hintLabel");
    row2->addWidget(m_connectBtn);
    row2->addWidget(m_disconnectBtn);
    row2->addStretch();
    row2->addWidget(connHint);
    connLayout->addLayout(row2);
    root->addWidget(connCard);

    // 主体：聊天记录 + 在线用户
    auto *body = new QHBoxLayout();
    body->setSpacing(8);
    m_chatView = new QTextBrowser(central);
    m_chatView->setObjectName("chatView");
    m_chatView->setOpenLinks(false);
    m_chatView->setPlaceholderText(QStringLiteral("聊天记录将显示在这里"));
    body->addWidget(m_chatView, 1);

    auto *side = new QVBoxLayout();
    side->setSpacing(4);
    m_userCountLabel = new QLabel(QStringLiteral("在线用户 (0)"), central);
    m_userCountLabel->setObjectName("panelTitle");
    m_userList = new QListWidget(central);
    m_userList->setObjectName("userList");
    m_userList->setFixedWidth(140);
    connect(m_userList, &QListWidget::itemDoubleClicked, this, &ClientWindow::onUserItemDoubleClicked);
    auto *userHint = new QLabel(QStringLiteral("双击用户\n可切换为私聊"), central);
    userHint->setObjectName("hintLabel");
    userHint->setAlignment(Qt::AlignCenter);
    side->addWidget(m_userCountLabel);
    side->addWidget(m_userList, 1);
    side->addWidget(userHint);
    body->addLayout(side);
    root->addLayout(body, 1);

    // 发送区
    auto *composeCard = new QWidget(central);
    composeCard->setObjectName("card");
    auto *compose = new QHBoxLayout(composeCard);
    compose->setContentsMargins(10, 8, 10, 8);
    compose->setSpacing(6);
    auto *toLabel = new QLabel(QStringLiteral("发送给"), composeCard);
    toLabel->setObjectName("panelTitle");
    m_targetCombo = new QComboBox(composeCard);
    m_targetCombo->setFixedWidth(122);
    m_targetCombo->addItem(QStringLiteral("所有人（广播）"), QString());
    m_targetCombo->setEnabled(false);
    connect(m_targetCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateComposeHint(); });
    m_input = new QLineEdit(composeCard);
    m_input->setPlaceholderText(QStringLiteral("请先连接服务器"));
    m_input->setEnabled(false);
    connect(m_input, &QLineEdit::returnPressed, this, &ClientWindow::onSendClicked);
    m_sendBtn = new QPushButton(QStringLiteral("发送"), composeCard);
    m_sendBtn->setObjectName("sendBtn");
    m_sendBtn->setCursor(Qt::PointingHandCursor);
    m_sendBtn->setEnabled(false);
    connect(m_sendBtn, &QPushButton::clicked, this, &ClientWindow::onSendClicked);
    compose->addWidget(toLabel);
    compose->addWidget(m_targetCombo);
    compose->addWidget(m_input, 1);
    compose->addWidget(m_sendBtn);
    root->addWidget(composeCard);

    central->setStyleSheet(QStringLiteral(R"(
        QWidget#central { background: #f3f4f6; }
        QLabel#appTitle { font-size: 15pt; font-weight: 700; color: #111827; }
        QLabel#panelTitle { font-weight: 600; color: #374151; }
        QLabel#hintLabel { color: #6b7280; font-size: 8.5pt; }
        QWidget#card { background: #ffffff; border: 1px solid #e5e7eb; border-radius: 8px; }
        QLineEdit, QSpinBox, QComboBox { background: #ffffff; border: 1px solid #d1d5db; border-radius: 6px; padding: 4px 8px; min-height: 22px; }
        QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled { background: #f9fafb; color: #9ca3af; }
        QPushButton#primaryBtn { background: #2563eb; color: #ffffff; border: none; border-radius: 6px; padding: 7px 20px; font-weight: 600; }
        QPushButton#primaryBtn:hover { background: #1d4ed8; }
        QPushButton#primaryBtn:disabled { background: #93c5fd; }
        QPushButton#secondaryBtn { background: #ffffff; color: #374151; border: 1px solid #d1d5db; border-radius: 6px; padding: 6px 18px; }
        QPushButton#secondaryBtn:hover { background: #f3f4f6; }
        QPushButton#secondaryBtn:disabled { color: #9ca3af; background: #f9fafb; }
        QPushButton#sendBtn { background: #059669; color: #ffffff; border: none; border-radius: 6px; padding: 7px 18px; font-weight: 600; }
        QPushButton#sendBtn:hover { background: #047857; }
        QPushButton#sendBtn:disabled { background: #6ee7b7; }
        QTextBrowser#chatView { background: #ffffff; border: 1px solid #e5e7eb; border-radius: 8px; padding: 6px; font-size: 9.5pt; }
        QListWidget#userList { background: #ffffff; border: 1px solid #e5e7eb; border-radius: 8px; padding: 4px; outline: none; }
        QListWidget#userList::item { padding: 6px 4px; border-radius: 4px; }
        QListWidget#userList::item:selected { background: #ede9fe; color: #5b21b6; }
    )"));

    setStatus(QStringLiteral("● 未连接"), QStringLiteral("#e5e7eb"), QStringLiteral("#374151"));
}

ClientWindow::~ClientWindow() = default;

void ClientWindow::setNickname(const QString &name)
{
    m_nameEdit->setText(name);
}

void ClientWindow::setHostPort(const QString &host, quint16 port)
{
    if (!host.isEmpty())
        m_hostEdit->setText(host);
    if (port >= 1024)
        m_portBox->setValue(port);
}

void ClientWindow::autoConnect()
{
    onConnectClicked();
}

void ClientWindow::closeEvent(QCloseEvent *event)
{
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_userClosing = true;
        m_socket->abort(); // 关闭窗口即断开，服务器靠 disconnected 检测并清理
    }
    event->accept();
}

void ClientWindow::setStatus(const QString &text, const QString &bg, const QString &fg)
{
    m_statusLabel->setText(text);
    m_statusLabel->setStyleSheet(QStringLiteral(
                                     "QLabel { background-color:%1; color:%2; border-radius:12px;"
                                     " padding:4px 12px; font-weight:600; }")
                                     .arg(bg, fg));
}

void ClientWindow::appendChatLine(const QString &time, const QString &speaker, const QString &text,
                                  const QString &speakerColor, bool privateTag, bool italic)
{
    const QString tag = privateTag ? QStringLiteral("<span style=\"color:#7e22ce; font-weight:700;\">【私聊】</span> ")
                                   : QString();
    QString html = QStringLiteral(
                       "<div style=\"margin:4px 0; line-height:145%;\">"
                       "[<span style=\"color:#9ca3af;\">%1</span>] %2"
                       "<span style=\"color:%3; font-weight:600;%5\">%4</span> "
                       "<span style=\"color:#1f2937;\">%6</span></div>")
                       .arg(time.toHtmlEscaped(), tag, speakerColor, speaker.toHtmlEscaped(),
                            italic ? QStringLiteral(" font-style:italic;") : QString(),
                            text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>")));
    m_chatView->append(html);
}

void ClientWindow::appendSystem(const QString &text, const QString &color)
{
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_chatView->append(QStringLiteral("<div style=\"margin:3px 0; font-style:italic;\">"
                                      "[<span style=\"color:#9ca3af;\">%1</span>] "
                                      "<span style=\"color:%2;\">%3</span></div>")
                           .arg(time, color, text.toHtmlEscaped()));
}

void ClientWindow::appendError(const QString &text)
{
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_chatView->append(QStringLiteral("<div style=\"margin:4px 0; background:#fef2f2; border:1px solid #fecaca;"
                                      " border-radius:4px; padding:4px 6px; color:#b91c1c;\">"
                                      "[<span style=\"color:#9ca3af;\">%1</span>] <b>提示：</b>%2</div>")
                           .arg(time, text.toHtmlEscaped()));
}

void ClientWindow::resetUiAfterClose(const QString &statusText, const QString &bg, const QString &fg)
{
    m_loggedIn = false;
    m_buffer.clear();
    setWindowTitle(QStringLiteral("多线程聊天室 · 客户端"));
    setStatus(statusText, bg, fg);

    m_hostEdit->setEnabled(true);
    m_portBox->setEnabled(true);
    m_nameEdit->setEnabled(true);
    m_connectBtn->setEnabled(true);
    m_disconnectBtn->setEnabled(false);
    m_input->setEnabled(false);
    m_sendBtn->setEnabled(false);
    m_targetCombo->setEnabled(false);
    m_input->clear();
    m_input->setPlaceholderText(QStringLiteral("请先连接服务器"));

    {
        QSignalBlocker blocker(m_targetCombo);
        m_targetCombo->clear();
        m_targetCombo->addItem(QStringLiteral("所有人（广播）"), QString());
    }
    m_userList->clear();
    m_userCountLabel->setText(QStringLiteral("在线用户 (0)"));
}

void ClientWindow::onConnectClicked()
{
    if (m_socket->state() != QAbstractSocket::UnconnectedState)
        return;

    const QString nick = m_nameEdit->text().trimmed();
    if (nick.isEmpty()) {
        setStatus(QStringLiteral("请输入昵称"), QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
        appendSystem(QStringLiteral("请先在「昵称」栏输入名字再点击连接。"), QStringLiteral("#b91c1c"));
        m_nameEdit->setFocus();
        return;
    }

    m_name = nick;
    m_host = m_hostEdit->text().trimmed().isEmpty() ? QStringLiteral("127.0.0.1") : m_hostEdit->text().trimmed();
    m_port = static_cast<quint16>(m_portBox->value());
    m_loggedIn = false;
    m_serverShutdown = false;
    m_userClosing = false;
    m_closeStatus.clear();
    m_buffer.clear();

    m_chatView->clear();
    appendSystem(QStringLiteral("正在连接服务器 %1:%2 ...").arg(m_host).arg(m_port));
    setStatus(QStringLiteral("正在连接..."), QStringLiteral("#fef3c7"), QStringLiteral("#92400e"));

    m_hostEdit->setEnabled(false);
    m_portBox->setEnabled(false);
    m_nameEdit->setEnabled(false);
    m_connectBtn->setEnabled(false);
    m_disconnectBtn->setEnabled(true);
    m_input->setEnabled(false);
    m_sendBtn->setEnabled(false);
    m_targetCombo->setEnabled(false);
    {
        QSignalBlocker blocker(m_targetCombo);
        m_targetCombo->clear();
        m_targetCombo->addItem(QStringLiteral("所有人（广播）"), QString());
    }
    m_userList->clear();
    m_userCountLabel->setText(QStringLiteral("在线用户 (0)"));

    m_socket->connectToHost(m_host, m_port);
}

void ClientWindow::onDisconnectClicked()
{
    if (m_socket->state() == QAbstractSocket::UnconnectedState)
        return;

    if (m_socket->state() == QAbstractSocket::ConnectingState) {
        // 正在连接时点击“断开”= 取消连接
        m_socket->abort();
        appendSystem(QStringLiteral("已取消连接。"));
        resetUiAfterClose(QStringLiteral("● 未连接"), QStringLiteral("#e5e7eb"), QStringLiteral("#374151"));
        return;
    }

    m_userClosing = true;
    m_disconnectBtn->setEnabled(false);
    setStatus(QStringLiteral("正在断开..."), QStringLiteral("#fef3c7"), QStringLiteral("#92400e"));
    m_socket->disconnectFromHost();
}

void ClientWindow::onSocketConnected()
{
    setStatus(QStringLiteral("已连接，正在登录..."), QStringLiteral("#dbeafe"), QStringLiteral("#1e40af"));
    sendJson(proto::makeLogin(m_name));
}

void ClientWindow::onSocketDisconnected()
{
    const bool wasLoggedIn = m_loggedIn;
    m_loggedIn = false;

    if (m_serverShutdown) {
        m_serverShutdown = false;
        appendSystem(QStringLiteral("服务器已停止，连接已断开。"), QStringLiteral("#b45309"));
        resetUiAfterClose(QStringLiteral("● 服务器已停止，已断开"), QStringLiteral("#fef3c7"),
                          QStringLiteral("#92400e"));
        appendSystem(QStringLiteral("等待服务器重新启动后，可再次点击「连接」重连。"));
    } else if (m_userClosing) {
        m_userClosing = false;
        appendSystem(QStringLiteral("你已主动断开与服务器的连接。"));
        resetUiAfterClose(QStringLiteral("● 已断开连接"), QStringLiteral("#e5e7eb"), QStringLiteral("#374151"));
    } else if (!m_closeStatus.isEmpty()) {
        const QString st = m_closeStatus;
        m_closeStatus.clear();
        resetUiAfterClose(st, QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
    } else if (wasLoggedIn) {
        appendError(QStringLiteral("与服务器的连接已断开（服务器关闭或网络异常），请检查后重连。"));
        resetUiAfterClose(QStringLiteral("● 连接已断开"), QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
    } else {
        resetUiAfterClose(QStringLiteral("● 未连接"), QStringLiteral("#e5e7eb"), QStringLiteral("#374151"));
    }
}

void ClientWindow::onSocketError(QAbstractSocket::SocketError err)
{
    if (err == QAbstractSocket::RemoteHostClosedError)
        return; // 服务器关闭/断开由 disconnected 统一提示

    const QString reason = m_socket->errorString();
    if (m_socket->state() == QAbstractSocket::UnconnectedState) {
        // 连接被拒绝、超时、主机不可达等：不会再触发 disconnected，这里直接恢复界面
        if (m_userClosing)
            return;
        appendError(QStringLiteral("连接失败：%1").arg(reason));
        resetUiAfterClose(QStringLiteral("● 连接失败：%1").arg(reason), QStringLiteral("#fee2e2"),
                          QStringLiteral("#991b1b"));
        appendSystem(QStringLiteral("请确认服务器已启动、地址与端口填写正确后再重试。"));
    } else {
        appendError(QStringLiteral("网络错误：%1").arg(reason));
    }
}

void ClientWindow::onSocketReadyRead()
{
    m_buffer.append(m_socket->readAll());

    // 按 '\n' 分帧，和服务器端保持一致
    int nl = -1;
    while ((nl = m_buffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_buffer.left(nl).trimmed();
        m_buffer.remove(0, nl + 1);
        if (line.isEmpty())
            continue;
        const proto::ParseResult r = proto::parseLine(line);
        if (!r.ok) {
            appendError(QStringLiteral("收到无法解析的数据：%1").arg(r.error));
            continue;
        }
        handleServerMessage(r.obj);
    }
    if (m_buffer.size() > proto::kMaxLineBytes) {
        m_buffer.clear();
        appendError(QStringLiteral("收到超长数据且缺少换行符，已清空接收缓冲。"));
    }
}

void ClientWindow::handleServerMessage(const QJsonObject &obj)
{
    const QString type = obj.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("login_result")) {
        if (!obj.value(QStringLiteral("ok")).toBool()) {
            const QString reason = obj.value(QStringLiteral("reason")).toString();
            appendError(QStringLiteral("登录失败：%1").arg(reason));
            m_closeStatus = QStringLiteral("● 登录失败");
            m_disconnectBtn->setEnabled(false);
            m_socket->disconnectFromHost();
            return;
        }
        m_loggedIn = true;
        m_name = obj.value(QStringLiteral("name")).toString();
        const QStringList users = usersFromJson(obj);
        refreshUserPanel(users);
        rebuildTargetCombo(users);
        setWindowTitle(QStringLiteral("多线程聊天室 · 客户端 - %1").arg(m_name));
        setStatus(QStringLiteral("● 已连接 · %1 @ %2:%3").arg(m_name, m_host).arg(m_port),
                  QStringLiteral("#dcfce7"), QStringLiteral("#166534"));
        appendSystem(QStringLiteral("登录成功，欢迎 %1！当前在线 %2 人。").arg(m_name).arg(users.size()),
                     QStringLiteral("#15803d"));
        m_hostEdit->setEnabled(false);
        m_portBox->setEnabled(false);
        m_nameEdit->setEnabled(false);
        m_connectBtn->setEnabled(false);
        m_disconnectBtn->setEnabled(true);
        m_input->setEnabled(true);
        m_sendBtn->setEnabled(true);
        m_targetCombo->setEnabled(true);
        updateComposeHint();
        m_input->setFocus();
        return;
    }

    if (type == QLatin1String("chat")) {
        const QString from = obj.value(QStringLiteral("from")).toString();
        const QString text = obj.value(QStringLiteral("text")).toString();
        const QString time = obj.value(QStringLiteral("time")).toString();
        const bool self = (from == m_name);
        appendChatLine(time, self ? QStringLiteral("%1（我）").arg(from) : from, text,
                       self ? QStringLiteral("#1d4ed8") : QStringLiteral("#0f766e"));
        return;
    }

    if (type == QLatin1String("private")) {
        const QString from = obj.value(QStringLiteral("from")).toString();
        const QString to = obj.value(QStringLiteral("to")).toString();
        const QString text = obj.value(QStringLiteral("text")).toString();
        const QString time = obj.value(QStringLiteral("time")).toString();
        const bool selfCopy = obj.value(QStringLiteral("self")).toBool();
        const QString speaker = selfCopy ? QStringLiteral("你 → %1").arg(to)
                                         : QStringLiteral("%1 → 你").arg(from);
        appendChatLine(time, speaker, text, QStringLiteral("#7e22ce"), true);
        return;
    }

    if (type == QLatin1String("system")) {
        appendSystem(QStringLiteral("系统：%1").arg(obj.value(QStringLiteral("text")).toString()));
        return;
    }

    if (type == QLatin1String("user_list")) {
        const QStringList users = usersFromJson(obj);
        refreshUserPanel(users);
        rebuildTargetCombo(users);
        return;
    }

    if (type == QLatin1String("error")) {
        appendError(QStringLiteral("服务器提示：%1").arg(obj.value(QStringLiteral("text")).toString()));
        return;
    }

    if (type == QLatin1String("server_shutdown")) {
        m_serverShutdown = true; // 具体提示在 disconnected 中统一给出
        return;
    }

    if (type == QLatin1String("pong"))
        return;
}

void ClientWindow::sendJson(const QJsonObject &obj)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    m_socket->write(proto::pack(obj));
}

void ClientWindow::onSendClicked()
{
    if (!m_loggedIn)
        return;
    const QString text = m_input->text().trimmed();
    if (text.isEmpty())
        return;

    const QString to = m_targetCombo->currentData().toString();
    if (to.isEmpty()) {
        sendJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                             {QStringLiteral("text"), text}});
    } else {
        sendJson(QJsonObject{{QStringLiteral("type"), QStringLiteral("private")},
                             {QStringLiteral("to"), to},
                             {QStringLiteral("text"), text}});
    }
    m_input->clear();
    m_input->setFocus();
}

void ClientWindow::refreshUserPanel(const QStringList &users)
{
    m_userList->clear();
    for (const QString &u : users) {
        auto *item = new QListWidgetItem(m_userList);
        item->setData(Qt::UserRole, u);
        if (u == m_name) {
            item->setText(QStringLiteral("%1（我）").arg(u));
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setForeground(QColor(QStringLiteral("#1d4ed8")));
        } else {
            item->setText(u);
            item->setForeground(QColor(QStringLiteral("#111827")));
        }
    }
    m_userCountLabel->setText(QStringLiteral("在线用户 (%1)").arg(users.size()));
}

void ClientWindow::rebuildTargetCombo(const QStringList &users)
{
    const QString prev = m_targetCombo->currentData().toString();
    QSignalBlocker blocker(m_targetCombo);
    m_targetCombo->clear();
    m_targetCombo->addItem(QStringLiteral("所有人（广播）"), QString());
    for (const QString &u : users) {
        if (u == m_name)
            continue;
        m_targetCombo->addItem(u, u);
    }
    const int idx = m_targetCombo->findData(prev);
    m_targetCombo->setCurrentIndex(idx >= 0 ? idx : 0);
}

void ClientWindow::onUserItemDoubleClicked(QListWidgetItem *item)
{
    if (!item || !m_loggedIn)
        return;
    const QString raw = item->data(Qt::UserRole).toString();
    if (raw.isEmpty() || raw == m_name)
        return;
    const int idx = m_targetCombo->findData(raw);
    if (idx >= 0) {
        m_targetCombo->setCurrentIndex(idx);
        m_input->setFocus();
    }
}

void ClientWindow::updateComposeHint()
{
    const QString to = m_targetCombo->currentData().toString();
    if (to.isEmpty())
        m_input->setPlaceholderText(QStringLiteral("输入消息，按 Enter 发送（所有人可见）"));
    else
        m_input->setPlaceholderText(QStringLiteral("输入私聊内容，仅 %1 可见，按 Enter 发送").arg(to));
}
