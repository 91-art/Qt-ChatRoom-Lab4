# 实验4：多线程程序设计 —— 基于 Qt 的多用户聊天室

东莞理工学院计算机科学与技术学院《Qt 应用程序开发》实验 4。

## 功能

- 客户机 / 服务器模型：`QTcpServer` 监听、`QTcpSocket` 收发，JSON 按行分帧（`\n`）
- 广播聊天：任意成员发送的消息广播到所有在线成员
- 在线用户列表：登录 / 退出 / 异常断开后，服务器与各客户端列表保持一致
- 私聊（选做）：消息经服务器中转，仅发送者与接收者可见
- 线程池（选做）：`QThreadPool` + `QRunnable` 并行解析 JSON；每连接保序队列保证单连接消息有序、不重复
- 异常处理：昵称唯一性校验、非法 JSON 提示、超长包断开保护、客户端强制结束不崩溃、服务器停止前通知客户端并支持重连
- 界面：服务器状态标签 / 彩色日志 / 在线列表 / 统计栏；客户端连接状态、广播 / 私聊切换、断线提示

## 目录结构（subdirs 工程）

```
ChatRoomLab4/
├── ChatRoomLab4.pro      # TEMPLATE = subdirs，SUBDIRS = server client
├── common/protocol.h     # 公共 JSON 协议与打包 / 解析工具
├── server/               # chatserver：服务器端
│   ├── server.pro
│   ├── main.cpp
│   ├── serverwindow.h / serverwindow.cpp
└── client/               # chatclient：客户端
    ├── client.pro
    ├── main.cpp
    └── clientwindow.h / clientwindow.cpp
```

## 构建与运行

环境：Qt 6.9.3（MinGW 64-bit）+ MinGW g++ 13.1 + qmake（Windows 11）。

```bash
mkdir build && cd build
qmake ../ChatRoomLab4.pro -spec win32-g++ CONFIG+=release
mingw32-make -j4
```

生成的可执行文件位于 `bin/chatserver.exe` 与 `bin/chatclient.exe`。

```bash
# 服务器（--autostart 启动后自动监听，--log 将日志写入文件）
bin/chatserver.exe --port 45678 --autostart --log server.log

# 客户端（--name 昵称，--autoconnect 自动连接）
bin/chatclient.exe --name Alice --autoconnect
bin/chatclient.exe --name Bob --autoconnect
```

## JSON 协议（一行一条）

| type | 方向 | 说明 |
|---|---|---|
| `login` | C → S | `{"type":"login","name":"Alice"}` |
| `login_result` | S → C | `{"type":"login_result","ok":true,"name":"Alice","reason":"","users":[...]}` |
| `chat` | S → C | 广播 `{"type":"chat","from":"Alice","text":"...","time":"21:30:05"}` |
| `private` | S → C | 私聊中转，`self` 区分发送者回执 / 接收者消息 |
| `system` | S → C | 加入 / 离开等系统提示 |
| `user_list` | S → C | 在线用户列表 |
| `error` | S → C | 错误提示（非法 JSON、昵称占用、目标不在线等） |
| `ping` / `pong` | C ↔ S | 心跳 |
| `server_shutdown` | S → C | 服务器停止前通知 |

## 线程模型

| 位置 | 所属线程 | 职责 |
|---|---|---|
| `ServerWindow`、`QTcpServer`、全部 `QTcpSocket`、会话表 / 用户名表、界面控件 | GUI 线程 | 接受连接、收发字节、路由广播 / 私聊、维护用户列表、更新界面 |
| `ParseTask`（`QRunnable`） | 线程池线程（最多 8 个） | 仅执行 `QJsonDocument::fromJson` 解析与校验，不访问界面和套接字 |
| 解析结果 | GUI 线程 | 通过 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 投递回 `handleParsedLine()` |

- 每个连接维护 `pendingLines + processing`，同一连接同一时刻只允许一个解析任务，保证该连接消息严格按到达顺序处理；多个连接之间可并行解析。
- 会话表、用户名表、用户列表只在 GUI 线程读写，无需加锁；线程池任务不持有任何界面 / 套接字对象。
- 客户端网络全部基于异步信号槽（`connected / readyRead / disconnected / errorOccurred`），没有阻塞等待，界面保持响应。

## 测试

测试脚本与截图见仓库外 `report_assets/`（实验报告附件）：

- 3 客户端同时在线与广播（`Alice` / `Bob` / `Carol`）
- 私聊（Alice ↔ Bob，经服务器中转，Carol 不可见）
- 主动退出、异常强杀进程、重名登录拒绝、服务器停止通知与重启重连
- 连续快速发送 100 条消息（一次 `sendall` 粘包）：0.563s 内按序全部广播，不重复不遗漏；非法 JSON 返回 `error`；超过 64KB 的无换行连接仅断开自身；服务器存活、界面仍可正常发言
