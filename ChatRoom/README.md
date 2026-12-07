# ChatRoom —— 基于 Qt 的多用户聊天室

Qt 应用程序开发 实验四（多线程程序设计）。

一个 TCP + JSON 行协议的多人聊天室：服务端用 `QTcpServer` 监听，固定大小的
线程池负责 socket 读写，客户端是 `QTcpSocket` 的图形界面程序。

## 目录结构

```
ChatRoom/
├── chatroom.pro            # subdirs 总工程
├── common/
│   ├── common.pri          # 头文件搜索路径
│   └── protocol.h          # 通信协议常量 + JSON 打包/解包
├── server/
│   ├── main.cpp
│   ├── chatserver.{h,cpp}  # 监听、用户表、广播/私聊路由（主线程）
│   ├── chatworker.{h,cpp}  # 线程池里的一个工作线程
│   ├── chatsession.{h,cpp} # 一个客户端连接（socket 属于工作线程）
│   ├── logger.{h,cpp}      # 日志同时写界面和 logs/*.log
│   └── serverwindow.{h,cpp}
└── client/
    ├── main.cpp
    ├── chatclient.{h,cpp}  # 连接、心跳、JSON 收发
    └── clientwindow.{h,cpp}
```

## 构建

Qt 5.12.11 + MinGW 7.3（Qt Creator 直接打开 `chatroom.pro` 即可）：

```bash
qmake chatroom.pro -spec win32-g++ CONFIG+=release
mingw32-make -j8
```

产物：`build/server/release/chatroom_server.exe`、`build/client/release/chatroom_client.exe`。

## 运行

```text
chatroom_server.exe --port 8888 --threads 4            # 界面点“启动服务”也可以
chatroom_server.exe --port 8888 --autostart            # 启动后自动监听
chatroom_client.exe --host 127.0.0.1 --port 8888 --nick 王祎豪
```

客户端连上以后：输入框回车发送广播；双击右侧在线用户名，或者直接输入
`@昵称 内容`，就是私聊；服务端可以发群公告。

## 协议

每条消息是一个紧凑 JSON，以 `\n` 结尾，字段如下：

| type | 方向 | 字段 | 说明 |
| --- | --- | --- | --- |
| join | C→S | name | 加入聊天室 |
| join_ok | S→C | id, name, users, online | 服务端分配的唯一昵称与当前用户列表 |
| chat | C→S / S→C | text / from, text, time, seq | 广播消息 |
| private | C→S / S→C | to, text / from, text, time | 私聊，由服务端中转 |
| userlist | S→C | users, online | 用户列表变化 |
| system | S→C | text, time | 加入/退出/公告等系统消息 |
| error | S→C | text | 错误提示（重名、目标不在线、并发已满） |
| ping / pong | 双向 | — | 心跳，5 秒一次，15 秒无数据判定失联 |

## 线程模型

| 对象 | 所在线程 | 职责 |
| --- | --- | --- |
| `ChatServer`、在线用户表 | 主线程 | accept、路由、广播、统计 |
| `ChatWorker` × N | 各自的工作线程 | 管理本线程的会话集合 |
| `ChatSession`、`QTcpSocket` | 工作线程 | 读写 socket、解析/序列化 JSON |

跨线程只走信号槽的队列连接：主线程用 `packetFor(id, data)` / `broadcastPacket(data)`
把下行数据投递给工作线程，工作线程把 `joined/chatReceived/...` 投回主线程。
在线用户表用 `QMutex` 保护，并发连接数用 `QSemaphore` 控制（默认 200）。

## 测试

`tools/loadtest.py` 是一个不依赖第三方库的压测/异常脚本：

```bash
python tools/loadtest.py --clients 30 --messages 3        # 广播：统计重复/缺失/耗时
python tools/loadtest.py --clients 10 --mode private      # 私聊：验证不串台
python tools/loadtest.py --clients 5  --mode abrupt       # RST 强断，验证服务端不崩
```

服务端日志在 `logs/server_*.log`，每条接入、加入、广播、私聊、离开都有记录，
可以直接和脚本输出的条数对账。
