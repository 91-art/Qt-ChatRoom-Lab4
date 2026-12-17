#pragma once

// ---------------------------------------------------------------------------
// common/protocol.h
// 实验4 多线程聊天室 —— 服务器与客户端共用的 JSON 协议工具（头文件即用即编译）
//
// 传输格式：一条消息 = 一个紧凑 JSON 对象 + '\n'（换行分帧）
// 消息类型：
//   login          客户端 -> 服务器  {"type":"login","name":"Alice"}
//   login_result   服务器 -> 客户端  {"type":"login_result","ok":true,"name":"Alice","users":[...]}
//   chat           双向（服务器广播）{"type":"chat","from":"Alice","text":"...","time":"21:30:05"}
//   private        服务器转发        {"type":"private","from":"A","to":"B","text":"...","time":"...","self":false}
//   system         服务器 -> 客户端  {"type":"system","text":"Alice 加入了聊天室","time":"..."}
//   user_list      服务器 -> 客户端  {"type":"user_list","users":[...]}
//   error          服务器 -> 客户端  {"type":"error","text":"..."}
//   ping / pong    心跳
//   server_shutdown 服务器停止前的通知
// ---------------------------------------------------------------------------

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>
#include <QStringList>

namespace proto {

inline constexpr quint16 kDefaultPort = 45678;
inline constexpr int kMaxNameLength = 20;
inline constexpr int kMaxMessageLength = 2000;
inline constexpr int kMaxLineBytes = 64 * 1024;

inline QString nowTimeString()
{
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
}

// 把 JSON 对象序列化成一行 UTF-8 文本（以 '\n' 结尾，便于按行分帧）
inline QByteArray pack(const QJsonObject &obj)
{
    QByteArray line = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    line.append('\n');
    return line;
}

struct ParseResult {
    bool ok = false;
    QJsonObject obj;
    QString error;
};

// 解析一行 JSON，失败时给出可读的中文错误
inline ParseResult parseLine(const QByteArray &line)
{
    ParseResult r;
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(line, &pe);
    if (pe.error != QJsonParseError::NoError) {
        r.error = QStringLiteral("JSON 解析错误: %1 (offset %2)").arg(pe.errorString()).arg(pe.offset);
        return r;
    }
    if (!doc.isObject()) {
        r.error = QStringLiteral("JSON 顶层必须是对象");
        return r;
    }
    r.obj = doc.object();
    if (!r.obj.value(QStringLiteral("type")).isString()) {
        r.error = QStringLiteral("缺少字符串字段 type");
        return r;
    }
    r.ok = true;
    return r;
}

inline QJsonObject makeLogin(const QString &name)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("login")},
                       {QStringLiteral("name"), name}};
}

inline QJsonObject makeLoginResult(bool ok, const QString &name, const QString &reason,
                                   const QStringList &users)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("login_result")},
                       {QStringLiteral("ok"), ok},
                       {QStringLiteral("name"), name},
                       {QStringLiteral("reason"), reason},
                       {QStringLiteral("users"), QJsonArray::fromStringList(users)}};
}

inline QJsonObject makeChat(const QString &from, const QString &text, const QString &time)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("chat")},
                       {QStringLiteral("from"), from},
                       {QStringLiteral("text"), text},
                       {QStringLiteral("time"), time}};
}

inline QJsonObject makePrivate(const QString &from, const QString &to, const QString &text,
                               const QString &time, bool self)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("private")},
                       {QStringLiteral("from"), from},
                       {QStringLiteral("to"), to},
                       {QStringLiteral("text"), text},
                       {QStringLiteral("time"), time},
                       {QStringLiteral("self"), self}};
}

inline QJsonObject makeSystem(const QString &text, const QString &time)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("system")},
                       {QStringLiteral("text"), text},
                       {QStringLiteral("time"), time}};
}

inline QJsonObject makeUserList(const QStringList &users)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("user_list")},
                       {QStringLiteral("users"), QJsonArray::fromStringList(users)}};
}

inline QJsonObject makeError(const QString &text)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("error")},
                       {QStringLiteral("text"), text}};
}

inline QJsonObject makePing()
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("ping")}};
}

inline QJsonObject makePong()
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("pong")}};
}

inline QJsonObject makeServerShutdown(const QString &text)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("server_shutdown")},
                       {QStringLiteral("text"), text}};
}

} // namespace proto
