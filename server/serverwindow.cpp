#include "serverwindow.h"
#include "protocol.h"

#include <QAbstractSocket>
#include <QDateTime>
#include <QFont>
#include <QHBoxLayout>
#include <QHostAddress>
#include <QLabel>
#include <QListWidget>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QSpinBox>
#include <QThread>
#include <QVBoxLayout>
#include <QWidget>

namespace {

QString oneLine(QString s)
{
    s.replace('\n', ' ');
    s.replace('\r', ' ');
    return s;
}

QString formatPeer(const QTcpSocket *sock)
{
    QHostAddress addr = sock->peerAddress();
    bool isV4 = false;
    const quint32 v4 = addr.toIPv4Address(&isV4);
    const QString ip = isV4 ? QHostAddress(v4).toString() : addr.toString();
    return QStringLiteral("%1:%2").arg(ip).arg(sock->peerPort());
}

void applyStatus(QLabel *label, const QString &text, const QString &bg, const QString &fg)
{
    label->setText(text);
    label->setStyleSheet(QStringLiteral(
                             "QLabel { background-color:%1; color:%2; border-radius:12px;"
                             " padding:4px 14px; font-weight:600; }")
                             .arg(bg, fg));
}

// 线程池任务：只做“解析一行 JSON”这一件纯计算工作，不触碰任何界面对象。
// 解析结果通过 QueuedConnection 投递回 GUI 线程的 handleParsedLine()。
class ParseTask : public QRunnable
{
public:
    ParseTask(ServerWindow *window, const QString &sid, const QByteArray &line)
        : m_window(window), m_sid(sid), m_line(line)
    {
    }

    void run() override
    {
        const proto::ParseResult r = proto::parseLine(m_line);
        // 以 m_window 作为上下文对象：窗口销毁后该事件自动丢弃
        QMetaObject::invokeMethod(
            m_window,
            [w = m_window, sid = m_sid, obj = r.obj, err = r.error]() {
                w->handleParsedLine(sid, obj, err);
            },
            Qt::QueuedConnection);
    }

private:
    ServerWindow *m_window;
    QString m_sid;
    QByteArray m_line;
};

} // namespace

ServerWindow::ServerWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("多线程聊天室 · 服务器端"));
    resize(880, 600);
    setMinimumSize(700, 360);

    // 线程池：限制并发解析线程数，避免无限制创建线程
    m_pool = QThreadPool::globalInstance();
    m_pool->setMaxThreadCount(qBound(2, QThread::idealThreadCount(), 8));

    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &ServerWindow::onNewConnection);

    // ---------------- 界面搭建 ----------------
    auto *central = new QWidget(this);
    central->setObjectName("central");
    setCentralWidget(central);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(16, 12, 16, 12);
    root->setSpacing(10);

    // 标题 + 状态
    auto *head = new QHBoxLayout();
    auto *titles = new QVBoxLayout();
    titles->setSpacing(0);
    auto *title = new QLabel(QStringLiteral("多线程聊天室 · 服务器端"), central);
    title->setObjectName("appTitle");
    auto *subtitle = new QLabel(QStringLiteral("QTcpServer 监听 · QThreadPool 并发解析 · JSON 协议"), central);
    subtitle->setObjectName("appSubtitle");
    titles->addWidget(title);
    titles->addWidget(subtitle);
    head->addLayout(titles);
    head->addStretch();
    m_statusLabel = new QLabel(central);
    m_statusLabel->setObjectName("statusLabel");
    head->addWidget(m_statusLabel, 0, Qt::AlignVCenter);
    root->addLayout(head);

    // 控制栏
    auto *ctrl = new QHBoxLayout();
    ctrl->setSpacing(8);
    auto *portLabel = new QLabel(QStringLiteral("监听端口"), central);
    m_portBox = new QSpinBox(central);
    m_portBox->setRange(1024, 65535);
    m_portBox->setValue(proto::kDefaultPort);
    m_portBox->setFixedWidth(96);
    m_startBtn = new QPushButton(QStringLiteral("启动服务器"), central);
    m_startBtn->setObjectName("primaryBtn");
    m_startBtn->setCursor(Qt::PointingHandCursor);
    connect(m_startBtn, &QPushButton::clicked, this, &ServerWindow::onStartStopClicked);
    m_poolLabel = new QLabel(central);
    m_poolLabel->setObjectName("hintLabel");
    m_poolLabel->setText(QStringLiteral("线程池：最多 %1 个并发线程").arg(m_pool->maxThreadCount()));
    ctrl->addWidget(portLabel);
    ctrl->addWidget(m_portBox);
    ctrl->addWidget(m_startBtn);
    ctrl->addSpacing(8);
    ctrl->addWidget(m_poolLabel);
    ctrl->addStretch();
    root->addLayout(ctrl);

    // 主体：左侧日志，右侧在线用户
    auto *body = new QHBoxLayout();
    body->setSpacing(10);

    auto *left = new QVBoxLayout();
    left->setSpacing(4);
    auto *logTitle = new QLabel(QStringLiteral("服务器日志"), central);
    logTitle->setObjectName("panelTitle");
    m_logView = new QPlainTextEdit(central);
    m_logView->setObjectName("logView");
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(3000);
    QFont mono(QStringLiteral("Consolas"), 9);
    mono.setStyleHint(QFont::Monospace);
    m_logView->setFont(mono);
    left->addWidget(logTitle);
    left->addWidget(m_logView, 1);
    body->addLayout(left, 1);

    auto *right = new QVBoxLayout();
    right->setSpacing(4);
    right->setSizeConstraint(QLayout::SetFixedSize);
    m_userCountLabel = new QLabel(QStringLiteral("在线用户 (0)"), central);
    m_userCountLabel->setObjectName("panelTitle");
    m_userList = new QListWidget(central);
    m_userList->setObjectName("userList");
    m_userList->setFixedWidth(180);
    m_userList->setMinimumHeight(150);
    auto *userHint = new QLabel(QStringLiteral("登录成功的成员会实时出现在这里"), central);
    userHint->setObjectName("hintLabel");
    userHint->setWordWrap(true);
    userHint->setFixedWidth(180);
    right->addWidget(m_userCountLabel);
    right->addWidget(m_userList, 1);
    right->addWidget(userHint);
    body->addLayout(right);
    root->addLayout(body, 1);

    // 底部统计
    m_statLabel = new QLabel(central);
    m_statLabel->setObjectName("statLabel");
    root->addWidget(m_statLabel);

    central->setStyleSheet(QStringLiteral(R"(
        QWidget#central { background: #f3f4f6; }
        QLabel#appTitle { font-size: 15pt; font-weight: 700; color: #111827; }
        QLabel#appSubtitle { color: #6b7280; font-size: 8.5pt; }
        QLabel#panelTitle { font-weight: 600; color: #374151; font-size: 9.5pt; }
        QLabel#hintLabel { color: #6b7280; font-size: 8.5pt; }
        QLabel#statLabel { color: #4b5563; font-size: 8.5pt; background: #ffffff; border: 1px solid #e5e7eb; border-radius: 6px; padding: 5px 10px; }
        QSpinBox { background: #ffffff; border: 1px solid #d1d5db; border-radius: 6px; padding: 4px 8px; min-height: 22px; }
        QPushButton#primaryBtn { background: #2563eb; color: #ffffff; border: none; border-radius: 6px; padding: 7px 18px; font-weight: 600; }
        QPushButton#primaryBtn:hover { background: #1d4ed8; }
        QPushButton#primaryBtn:pressed { background: #1e40af; }
        QPushButton#primaryBtn:disabled { background: #93c5fd; }
        QPlainTextEdit#logView { background: #ffffff; border: 1px solid #e5e7eb; border-radius: 8px; padding: 6px; }
        QListWidget#userList { background: #ffffff; border: 1px solid #e5e7eb; border-radius: 8px; padding: 4px; outline: none; }
        QListWidget#userList::item { padding: 6px 6px; border-radius: 4px; }
        QListWidget#userList::item:selected { background: #dbeafe; color: #1e40af; }
    )"));

    applyStatus(m_statusLabel, QStringLiteral("● 已停止"), QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
    updateStats();
}

ServerWindow::~ServerWindow()
{
    // 关闭窗口时避免悬挂的套接字信号
    for (QTcpSocket *sock : m_drainingSockets) {
        if (sock) {
            QObject::disconnect(sock, nullptr, this, nullptr);
            sock->abort();
            delete sock;
        }
    }
    m_drainingSockets.clear();
    for (ClientSession *s : m_sessions) {
        if (s->socket) {
            s->socket->disconnect(this);
            s->socket->abort();
        }
        delete s;
    }
    m_sessions.clear();
    m_nameToId.clear();
    m_pool->waitForDone(2000);
}

void ServerWindow::setPort(quint16 port)
{
    m_portBox->setValue(port);
}

void ServerWindow::setLogFile(const QString &path)
{
    if (m_logFile.isOpen())
        m_logFile.close();
    m_logFile.setFileName(path);
    if (!m_logFile.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        m_logView->appendHtml(QStringLiteral("<span style=\"color:#b91c1c\">[警告] 无法写入日志文件：%1</span>")
                                  .arg(path.toHtmlEscaped()));
        return;
    }
    logLine(QStringLiteral("================ 服务器日志会话开始 ================"), QStringLiteral("#6b7280"));
}

bool ServerWindow::startListening(quint16 port)
{
    if (m_server->isListening())
        return true;
    if (!m_server->listen(QHostAddress::Any, port)) {
        logLine(QStringLiteral("启动失败：%1").arg(m_server->errorString()), QStringLiteral("#b91c1c"));
        applyStatus(m_statusLabel, QStringLiteral("● 启动失败"), QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
        return false;
    }
    m_portBox->setValue(port);
    m_portBox->setEnabled(false);
    m_startBtn->setText(QStringLiteral("停止服务器"));
    applyStatus(m_statusLabel, QStringLiteral("● 运行中 · 端口 %1").arg(port), QStringLiteral("#dcfce7"),
                QStringLiteral("#166534"));
    logLine(QStringLiteral("服务器已启动，监听 0.0.0.0:%1（线程池最大并发 %2 线程）")
                .arg(port)
                .arg(m_pool->maxThreadCount()),
            QStringLiteral("#15803d"));
    updateStats();
    return true;
}

void ServerWindow::onStartStopClicked()
{
    if (m_server->isListening()) {
        stopServer();
    } else {
        startListening(static_cast<quint16>(m_portBox->value()));
    }
}

void ServerWindow::stopServer()
{
    const int onlineBefore = onlineNames().size();
    const auto sessions = m_sessions;
    m_sessions.clear();
    m_nameToId.clear();

    for (ClientSession *s : sessions) {
        QTcpSocket *sock = s->socket;
        if (sock) {
            if (sock->state() == QAbstractSocket::ConnectedState) {
                sock->write(proto::pack(proto::makeServerShutdown(QStringLiteral("服务器已停止，连接已断开"))));
                sock->flush();
            }
            QObject::disconnect(sock, nullptr, this, nullptr);
            sock->disconnectFromHost();
            m_drainingSockets.append(sock);
            // 套接字真正断开后释放（若已提前出错也保证只删除一次）
            auto cleanup = [this, sock]() {
                if (m_drainingSockets.removeAll(sock) > 0)
                    sock->deleteLater();
            };
            connect(sock, &QTcpSocket::disconnected, this, cleanup);
            connect(sock, &QTcpSocket::errorOccurred, this, [cleanup](QAbstractSocket::SocketError) { cleanup(); });
        }
        delete s;
    }

    if (m_server->isListening())
        m_server->close();

    m_portBox->setEnabled(true);
    m_startBtn->setText(QStringLiteral("启动服务器"));
    m_userList->clear();
    m_userCountLabel->setText(QStringLiteral("在线用户 (0)"));
    applyStatus(m_statusLabel, QStringLiteral("● 已停止"), QStringLiteral("#fee2e2"), QStringLiteral("#991b1b"));
    logLine(QStringLiteral("服务器已停止，已通知并断开 %1 个在线客户端").arg(onlineBefore), QStringLiteral("#b45309"));
    updateStats();
}

void ServerWindow::onNewConnection()
{
    while (m_server->hasPendingConnections()) {
        QTcpSocket *sock = m_server->nextPendingConnection();
        auto *s = new ClientSession;
        s->id = QStringLiteral("C%1").arg(m_nextConnId++);
        s->socket = sock;
        s->peer = formatPeer(sock);
        m_sessions.insert(s->id, s);

        const QString id = s->id;
        connect(sock, &QTcpSocket::readyRead, this, [this, id]() { onSocketReadyRead(id); });
        connect(sock, &QTcpSocket::disconnected, this, [this, id]() { onSocketDisconnected(id); });
        connect(sock, &QTcpSocket::errorOccurred, this,
                [this, id](QAbstractSocket::SocketError e) { onSocketError(id, e); });

        logLine(QStringLiteral("[连接] 新客户端 %1 已接入 (%2)").arg(id, s->peer), QStringLiteral("#0f766e"));
    }
}

void ServerWindow::onSocketReadyRead(const QString &sid)
{
    ClientSession *s = m_sessions.value(sid, nullptr);
    if (!s || !s->socket)
        return;

    s->buffer.append(s->socket->readAll());

    // 按 '\n' 分帧：一次 readyRead 可能收到半条、一条或多条消息
    int nl = -1;
    while ((nl = s->buffer.indexOf('\n')) >= 0) {
        const QByteArray line = s->buffer.left(nl).trimmed();
        s->buffer.remove(0, nl + 1);
        if (!line.isEmpty())
            s->pendingLines.append(QString::fromUtf8(line));
    }

    // 防御：迟迟没有换行符且缓冲超过上限，断开该连接，避免内存被撑爆
    if (s->buffer.size() > proto::kMaxLineBytes) {
        logLine(QStringLiteral("[异常] %1 单行数据超过 %2 字节，已断开该连接").arg(s->id).arg(proto::kMaxLineBytes),
                QStringLiteral("#b91c1c"));
        sendTo(s, proto::makeError(QStringLiteral("消息过长或缺少换行符，连接已断开")));
        s->buffer.clear();
        s->pendingLines.clear();
        s->socket->disconnectFromHost();
        return;
    }

    pumpSession(s);
}

void ServerWindow::pumpSession(ClientSession *s)
{
    // 同一个连接同一时刻只允许一个解析任务在跑 => 该连接的消息严格按到达顺序处理
    if (!s || s->processing || s->pendingLines.isEmpty())
        return;
    s->processing = true;
    const QByteArray line = s->pendingLines.takeFirst().toUtf8();
    m_pool->start(new ParseTask(this, s->id, line));
}

void ServerWindow::handleParsedLine(const QString &sessionId, const QJsonObject &obj, const QString &error)
{
    ClientSession *s = m_sessions.value(sessionId, nullptr);
    if (!s)
        return; // 连接已断开，丢弃迟到的解析结果

    s->processing = false;

    if (!error.isEmpty()) {
        logLine(QStringLiteral("[解析失败] %1：%2").arg(s->id, error), QStringLiteral("#b91c1c"));
        sendTo(s, proto::makeError(QStringLiteral("消息格式错误：%1").arg(error)));
    } else {
        processLine(s, obj);
    }

    // 处理过程中可能触发断开/停服，重新确认会话仍存在后再继续处理下一条
    if (m_sessions.contains(sessionId))
        pumpSession(m_sessions.value(sessionId));
}

void ServerWindow::processLine(ClientSession *s, const QJsonObject &obj)
{
    const QString type = obj.value(QStringLiteral("type")).toString();

    if (type == QLatin1String("login")) {
        if (s->loggedIn) {
            sendTo(s, proto::makeError(QStringLiteral("已经登录，请勿重复登录")));
            return;
        }
        processLogin(s, obj);
        return;
    }
    if (type == QLatin1String("ping")) {
        sendTo(s, proto::makePong());
        return;
    }
    if (!s->loggedIn) {
        logLine(QStringLiteral("[拒绝] 未登录连接 %1 发送了 %2 消息").arg(s->id, type), QStringLiteral("#b45309"));
        sendTo(s, proto::makeError(QStringLiteral("请先登录")));
        return;
    }

    if (type == QLatin1String("chat")) {
        handleChat(s, obj);
    } else if (type == QLatin1String("private")) {
        handlePrivate(s, obj);
    } else if (type == QLatin1String("logout")) {
        logLine(QStringLiteral("[登出] %1 (%2) 主动退出").arg(s->name, s->id), QStringLiteral("#b45309"));
        s->socket->disconnectFromHost();
    } else {
        logLine(QStringLiteral("[未知类型] %1 发送了 %2").arg(s->id, type), QStringLiteral("#b45309"));
        sendTo(s, proto::makeError(QStringLiteral("未知消息类型：%1").arg(type)));
    }
}

void ServerWindow::processLogin(ClientSession *s, const QJsonObject &obj)
{
    bool ok = false;
    const QString rawName = obj.value(QStringLiteral("name")).toString();
    const QString name = sanitizeName(rawName, &ok);

    if (!ok) {
        sendTo(s, proto::makeLoginResult(false, QString(),
                                         QStringLiteral("昵称需为 1~%1 个字符，且不能包含控制字符")
                                             .arg(proto::kMaxNameLength),
                                         QStringList()));
        logLine(QStringLiteral("[登录失败] %1 昵称不合法：%2").arg(s->id, oneLine(rawName.left(30))),
                QStringLiteral("#b45309"));
        return;
    }
    if (m_nameToId.contains(name)) {
        sendTo(s, proto::makeLoginResult(false, name, QStringLiteral("昵称「%1」已被占用，请更换").arg(name),
                                         QStringList()));
        logLine(QStringLiteral("[登录失败] %1 昵称「%2」已被占用").arg(s->id, name), QStringLiteral("#b45309"));
        return;
    }

    s->loggedIn = true;
    s->name = name;
    m_nameToId.insert(name, s->id);
    m_joinCount++;

    sendTo(s, proto::makeLoginResult(true, name, QString(), onlineNames()));
    logLine(QStringLiteral("[登录] %1 (%2, %3) 登录成功，当前在线 %4 人：[%5]")
                .arg(name, s->id, s->peer)
                .arg(onlineNames().size())
                .arg(onlineNames().join(QStringLiteral(", "))),
            QStringLiteral("#15803d"));

    broadcastSystem(QStringLiteral("%1 加入了聊天室").arg(name));
    broadcastUserList();
    updateStats();
}

void ServerWindow::handleChat(ClientSession *s, const QJsonObject &obj)
{
    QString text = obj.value(QStringLiteral("text")).toString().trimmed();
    if (text.isEmpty()) {
        sendTo(s, proto::makeError(QStringLiteral("消息内容不能为空")));
        return;
    }
    if (text.size() > proto::kMaxMessageLength)
        text = text.left(proto::kMaxMessageLength);

    const QString time = proto::nowTimeString();
    const int receivers = onlineNames().size();
    broadcast(proto::makeChat(s->name, text, time));
    m_broadcastCount++;
    updateStats();
    logLine(QStringLiteral("[广播] %1：%2（送达 %3 人）").arg(s->name, oneLine(text.left(120))).arg(receivers),
            QStringLiteral("#1d4ed8"));
}

void ServerWindow::handlePrivate(ClientSession *s, const QJsonObject &obj)
{
    const QString to = obj.value(QStringLiteral("to")).toString().trimmed();
    QString text = obj.value(QStringLiteral("text")).toString().trimmed();
    if (text.isEmpty()) {
        sendTo(s, proto::makeError(QStringLiteral("私聊内容不能为空")));
        return;
    }
    if (text.size() > proto::kMaxMessageLength)
        text = text.left(proto::kMaxMessageLength);
    if (to == s->name) {
        sendTo(s, proto::makeError(QStringLiteral("不能给自己发送私聊")));
        return;
    }

    const auto it = m_nameToId.constFind(to);
    ClientSession *target = (it == m_nameToId.constEnd()) ? nullptr : m_sessions.value(it.value(), nullptr);
    if (!target || !target->loggedIn) {
        logLine(QStringLiteral("[私聊失败] %1 → %2：目标不在线").arg(s->name, to), QStringLiteral("#b45309"));
        sendTo(s, proto::makeError(QStringLiteral("用户「%1」不在线，私聊未送达").arg(to)));
        return;
    }

    const QString time = proto::nowTimeString();
    // 经服务器中转：发送者收到带 self=true 的回执副本，接收者收到正常私聊
    sendTo(s, proto::makePrivate(s->name, to, text, time, true));
    sendTo(target, proto::makePrivate(s->name, to, text, time, false));
    m_privateCount++;
    updateStats();
    logLine(QStringLiteral("[私聊] %1 → %2：%3（服务器中转，仅双方可见）").arg(s->name, to, oneLine(text.left(120))),
            QStringLiteral("#7e22ce"));
}

void ServerWindow::sendTo(ClientSession *s, const QJsonObject &obj)
{
    if (!s || !s->socket || s->socket->state() != QAbstractSocket::ConnectedState)
        return;
    const QByteArray data = proto::pack(obj);
    if (s->socket->write(data) < 0) {
        const QString who = s->name.isEmpty() ? s->id : s->name;
        logLine(QStringLiteral("[发送失败] %1：%2").arg(who, s->socket->errorString()), QStringLiteral("#b91c1c"));
    }
}

void ServerWindow::broadcast(const QJsonObject &obj, const QString &excludeId)
{
    for (ClientSession *s : m_sessions) {
        if (!s->loggedIn || s->id == excludeId)
            continue;
        sendTo(s, obj);
    }
}

void ServerWindow::broadcastSystem(const QString &text)
{
    broadcast(proto::makeSystem(text, proto::nowTimeString()));
    logLine(QStringLiteral("[系统] %1").arg(text), QStringLiteral("#6b7280"));
}

void ServerWindow::broadcastUserList()
{
    const QStringList names = onlineNames();
    broadcast(proto::makeUserList(names));
    logLine(QStringLiteral("[广播] 用户列表 → [%1]").arg(names.join(QStringLiteral(", "))), QStringLiteral("#1d4ed8"));
    // 服务器界面上的在线用户列表始终由同一份权威数据刷新
    m_userList->clear();
    for (const QString &n : names)
        m_userList->addItem(n);
    m_userCountLabel->setText(QStringLiteral("在线用户 (%1)").arg(names.size()));
}

QStringList ServerWindow::onlineNames() const
{
    QStringList names;
    for (ClientSession *s : m_sessions) {
        if (s->loggedIn)
            names.append(s->name);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

void ServerWindow::onSocketDisconnected(const QString &sid)
{
    ClientSession *s = m_sessions.value(sid, nullptr);
    if (!s)
        return;

    const bool wasLoggedIn = s->loggedIn;
    const QString name = s->name;
    const QString peer = s->peer;
    const bool alreadyLeaving = s->closing;

    destroySession(sid);

    if (alreadyLeaving)
        return; // 停服流程中已由 stopServer() 处理，不再重复广播

    if (wasLoggedIn) {
        logLine(QStringLiteral("[断开] 客户端「%1」连接断开，剩余在线 %2 人").arg(name).arg(onlineNames().size()),
                QStringLiteral("#b45309"));
        broadcastSystem(QStringLiteral("%1 离开了聊天室").arg(name));
        broadcastUserList();
    } else {
        logLine(QStringLiteral("[断开] 未登录连接 %1 (%2) 已断开").arg(sid, peer), QStringLiteral("#6b7280"));
    }
    updateStats();
}

void ServerWindow::onSocketError(const QString &sid, QAbstractSocket::SocketError err)
{
    if (err == QAbstractSocket::RemoteHostClosedError)
        return; // 正常关闭由 disconnected 统一处理
    ClientSession *s = m_sessions.value(sid, nullptr);
    if (!s || !s->socket)
        return;
    const QString who = s->name.isEmpty() ? s->id : QStringLiteral("%1(%2)").arg(s->name, s->id);
    logLine(QStringLiteral("[网络错误] %1：%2").arg(who, s->socket->errorString()), QStringLiteral("#b91c1c"));
}

void ServerWindow::destroySession(const QString &sid)
{
    ClientSession *s = m_sessions.take(sid);
    if (!s)
        return;
    if (s->loggedIn)
        m_nameToId.remove(s->name);
    if (s->socket) {
        s->socket->disconnect(this);
        s->socket->deleteLater();
    }
    delete s;
}

QString ServerWindow::sanitizeName(const QString &raw, bool *ok)
{
    const QString name = raw.trimmed();
    *ok = false;
    if (name.isEmpty() || name.size() > proto::kMaxNameLength)
        return name;
    for (const QChar &c : name) {
        if (c.category() == QChar::Other_Control || c == QLatin1Char('\n') || c == QLatin1Char('\r'))
            return name;
    }
    *ok = true;
    return name;
}

void ServerWindow::logLine(const QString &text, const QString &color)
{
    if (!m_logView)
        return;
    const QString time = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    const QString c = color.isEmpty() ? QStringLiteral("#111827") : color;
    m_logView->appendHtml(QStringLiteral("<span style=\"color:#9ca3af\">[%1]</span> "
                                         "<span style=\"color:%2\">%3</span>")
                              .arg(time, c, text.toHtmlEscaped()));
    if (m_logFile.isOpen()) {
        const QString plain = QStringLiteral("[%1] %2\n")
                                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), text);
        m_logFile.write(plain.toUtf8());
        m_logFile.flush();
    }
}

void ServerWindow::updateStats()
{
    if (!m_statLabel)
        return;
    const int online = onlineNames().size();
    m_statLabel->setText(QStringLiteral("统计：广播 %1 条 · 私聊 %2 条 · 累计加入 %3 人次 · 当前在线 %4 人")
                             .arg(m_broadcastCount)
                             .arg(m_privateCount)
                             .arg(m_joinCount)
                             .arg(online));
}
