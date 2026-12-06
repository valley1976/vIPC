# 第 6 课：serve —— 控制面 RPC

> 目标：能用 `serve::Event_loop` + `serve::Server` / `serve::Client` 写一个自己的 RPC 服务，
> 并说清它和 Channel 数据面的边界。
> 前置：[03_multi_process.md](03_multi_process.md)（attach 与 supervisor 的通信）。

---

## 1. 本章解决什么问题

Valley 里其实一直有两条通道：

```text
数据面：ipc::Channel  → 共享内存，搬 payload（图像、点云、IMU 流）
控制面：serve         → 请求/响应，传"命令"和"状态"（attach、查询、配置下发）
```

第 3 课的 attach 就是走控制面：Broker 用 `serve::Client` 连上 supervisor 的
`serve::Server`，发一条 `Attach_request`，拿回 `Attach_response`。
supervisor 的控制端点、monitor 的统计查询，也都是 serve。

所以 serve 不是"另一个中间件"，而是 **Valley 自己的 RPC 层**：

| 需求 | 用 serve | 不要用 serve |
|---|---|---|
| 请求/响应（"给我当前状态"） | ✅ | |
| 命令下发（"切换模式"） | ✅ | |
| 跨机控制（TCP） | ✅（可信网络） | |
| 搬 2MB 图像 | | ❌ 用 Channel；单条消息上限 4MB |
| 高频率小消息（1kHz+） | 勉强 | ❌ 优先 Channel + Event |

---

## 2. 四个概念

| 概念 | 作用 |
|---|---|
| `serve::Address` | 地址：`ipc://name`（同机）或 `tcp://host:port`（跨机） |
| `serve::Event_loop` | 事件循环；所有回调都在这个线程上执行 |
| `serve::Server` | 服务端：注册方法、发通知、广播 |
| `serve::Client` | 客户端：连接、发请求、发通知 |
| `serve::rpc::Status` | 状态码：`OK = 0`，1..23 框架保留，`>= 100` 可作业务码；handler 用 `response.set_status()` 设置 |
| `serve::Method_handler` | `(session, const Message& request, Message& response)`，回填 payload 和 status |
| `serve::Response_handler` | `(Message response)`，客户端从 `response.status()` / `response.payload()` 取值 |

```text
  client                                   server
    |  connect_async()  ------------------->  on_connected
    |  request(method, payload) -->  REQUEST
    |                                        handler(session, request, response)
    |                                          response.set_status(...)
    |                                          response.payload() = ...
    |  on_response(Message) <--  RESPONSE
    |  notify(method, payload) -->  NOTIFICATION（单向，无响应）
```

方法号是 `std::uint16_t`，由双方约定：注册用几号，请求就用几号。

---

## 3. 最小 echo 服务

一个进程里同时起服务端和客户端，最容易验证（`serve/serve.h` 是伞形头）：

```cpp
#include "serve/serve.h"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include <vector>

int main()
{
    serve::Event_loop loop("echo");
    loop.start();                                   // BACKGROUND：起线程后立刻返回

    const auto suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const std::string address = "ipc://echo_" + suffix;

    // 1) 服务端：注册方法 1，把请求 payload 原样回填
    auto server = std::make_shared<serve::Server>(loop, address);
    if (!server->register_method(
            1, [](const serve::Session_base::Ptr&, const serve::Message& request,
                  serve::Message& response) {
                // 成功时 status 已经是 OK，只需要回填 payload
                response.payload() = request.payload();
            })) {
        std::fprintf(stderr, "register_method failed\n");
        return 1;
    }
    if (!server->start()) {
        std::fprintf(stderr, "server start failed: %s\n",
                     server->address_error().message().c_str());
        return 1;
    }

    // 2) 客户端：连上之后发一条请求
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};
    const std::vector<std::byte> payload{std::byte{'p'}, std::byte{'i'},
                                         std::byte{'n'}, std::byte{'g'}};

    auto client = std::make_shared<serve::Client>(loop, server->address());
    std::weak_ptr<serve::Client> weak_client = client;
    client->set_on_connected([weak_client, &done, &ok, payload] {
        auto connected = weak_client.lock();
        if (!connected)
            return;
        (void)connected->request(
            1, payload,
            [&done, &ok, payload](serve::Message response) {
                ok.store(response.status() ==
                                 static_cast<std::uint32_t>(serve::rpc::Status::OK) &&
                             response.payload() == payload,
                         std::memory_order_release);
                done.store(true, std::memory_order_release);
            },
            std::chrono::seconds{3});
    });
    client->connect_async(std::chrono::seconds{2});

    // 3) 等回调（回调在 loop 线程，这里只轮询标志位）
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds{5};
    while (!done.load(std::memory_order_acquire) &&
           std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds{1});

    const bool success = done.load() && ok.load();
    client->disconnect();
    client.reset();
    server.reset();          // 先 reset 再停 loop
    loop.stop();

    std::printf(success ? "echo ok\n" : "echo failed\n");
    return success ? 0 : 1;
}
```

四个必须记住的点：

| 点 | 说明 |
|---|---|
| `Server` / `Client` 必须 `shared_ptr` 托管 | 内部用 `shared_from_this`，栈对象会在回调用到一半时销毁 |
| 回调都在 loop 线程 | 别在回调里做长阻塞；跨线程投递用 `loop.post(...)` |
| 先 `reset()` 再 `loop.stop()` | 否则会话析构时会踩到已经停掉的 loop |
| 地址唯一 | 同机 IPC 名重复会 `start()` 失败，demo 里用时间戳后缀 |

---

## 4. 通知与广播

请求/响应要等回包；**通知（notification）是单向的**，适合"状态变了，告诉一声"：

```cpp
// 服务端注册通知处理（没有 response 参数，也不回包）
server->register_notification(
    7, [](const serve::Session_base::Ptr&, const serve::Message& message) {
        // 只读 message.payload()；抛异常会被框架吞掉
    });

// 客户端发通知
client->notify(7, payload);
```

服务端还能广播：

```cpp
server->broadcast_notify(7, payload);   // 发给所有会话

auto on_each = [](std::uint64_t session_id, serve::Message response) {
    // 每个会话一条 response：response.status() / response.payload()
};
server->broadcast_request(7, payload, on_each);
```

选型：能丢、只关心"最新状态"用 notification；需要确认对方收到、要回包用 request。
事件语义（位图、不丢位）仍然用 `ipc::Event` / `ipc::Notification`（第 2 课），
serve 的通知是**按连接**的，断线就没了。

---

## 5. 地址与传输

```cpp
serve::Address::make_ipc_address("valley-drive");   // ipc://vIPC-CHN-valley-drive
serve::Address::parse("tcp://127.0.0.1:7000");      // TCP，跨机
```

- `ipc://`：同机，Windows 是命名管道，Linux 是 UNIX domain socket；
- `tcp://`：跨机，**没有 TLS、没有鉴权**，只适合可信网络；
- supervisor 的控制端点就是 `make_ipc_address(application, socket_dir)` 生成的，
  所以第 3 课里客户端才只需要 `application` 名（第 3 课 §2）。

---

## 6. 跨机：TCP 用法

### 6.1 什么时候用 TCP

```text
同机                → 一律 ipc://（命名管道 / UNIX socket），延迟低一个量级
跨机控制（下发命令、查询状态） → tcp://
跨机搬数据          → 不要用 serve；Valley 的数据面只在单机内
```

设计文档里的实测（16B payload、单连接 ping-pong，单位 µs）：

| 场景 | IPC | TCP |
|---|---:|---:|
| Windows 单 loop | 6.4–7.2 | 35–36 |
| WSL2 单 loop | 5.4 | 9.8 |
| 4 连接聚合吞吐（Windows） | ~158k 往返/s | ~38k 往返/s |

所以：**同机永远优先 IPC，TCP 只为跨机存在**。

### 6.2 服务端绑定与端口回填

```cpp
// 监听所有网卡、端口交给系统分配；启动后回读实际端口
auto server = std::make_shared<serve::Server>(loop, "tcp://0.0.0.0:0");
server->register_method(1, echo_handler);   // 处理函数同第 3 节

if (!server->start()) {
    std::fprintf(stderr, "start failed: %s\n",
                 server->address_error().message().c_str());
    return 1;
}
std::printf("listening on %s\n", server->address().c_str());
std::printf("port=%d\n", server->port());     // 0 端口会被回填成实际端口
```

- `tcp://0.0.0.0:0`：监听所有网卡，端口由系统分配；
- `tcp://127.0.0.1:7000`：只允许本机连（最安全的默认写法）；
- 端口固定写死时，`start()` 失败先看 `address_error()`（多半是端口被占）。

### 6.3 客户端连接

```cpp
auto client = std::make_shared<serve::Client>(
    loop, "tcp://192.168.1.20:" + std::to_string(port));

client->set_error_handler([](const std::error_code& error) {
    std::fprintf(stderr, "connect error: %s\n", error.message().c_str());
});
client->set_on_disconnected([] {
    // 公开的 serve::Client 没有自动重连，这里自己决定策略
});
client->connect_async(std::chrono::seconds{3});
```

三点注意：

1. `tcp://` 的 host 只接受 **IP 字面量**，不做 DNS（要域名自己先解析）；
2. 连接失败走 `set_error_handler`，不是抛异常；
3. 断线后**没有自动重连**：`on_disconnected` 里决定是重新 `connect_async()` 还是退出；
   断线时在飞的请求会以 `rpc::Status::CONNECTION_CLOSED` 结束。

### 6.4 保活（跨机必配）

```cpp
// 两端都设：5 秒发一次 PING，15 秒收不到 PONG 判定断开
server->setup_keepalive(std::chrono::seconds{5}, std::chrono::seconds{15});
client->setup_keepalive(std::chrono::seconds{5}, std::chrono::seconds{15});
```

默认关闭。跨机链路（尤其经过 NAT / 负载均衡）不配保活，会出现"TCP 还连着、
对端进程已经没了"的假连接。

### 6.5 安全边界：TCP 只适合可信网络

`serve` 的 TCP **没有 TLS、没有鉴权、没有访问控制**——这是明确的设计取舍，不是遗漏。
所以：

```text
× 不要把 TCP 端口暴露到公网
× 不要用它传敏感数据
√ 放在可信网段 / 专线 / VPN 里
√ 只监听 loopback，跨机用 SSH 端口转发或前置代理
√ 需要加密和认证时，在 serve 外面套一层（TLS 代理 / 网关）
```

另外两条跨机约束：

- **协议版本**：握手只校验协议识别字，两端要用同一版本的 SDK（rc18 ↔ rc18）；
- **字节序**：帧头按本机字节序编码，不做转换；跨机请保证两端同架构、同字节序。

### 6.6 同机回环验证（不用两台机器）

把服务端绑 `127.0.0.1:0`、客户端连 `127.0.0.1:<回填端口>`，就是第 3 节的 echo 例子
换成 TCP，行为一致。真正上线前再用两台机器验证防火墙与路由。

---

## 7. RPC 约定：方法号、能力协商与状态码

### 7.1 方法号怎么定

方法号是 `std::uint16_t`，**0 保留**（`request(0, ...)` 直接返回 false）。建议集中定义：

```cpp
namespace rpc_method
{
constexpr std::uint16_t GET_STATE = 1;      // 请求：查状态
constexpr std::uint16_t SET_MODE  = 2;      // 请求：切模式
constexpr std::uint16_t STATE_CHANGED = 101; // 通知：状态变化（独立号段，避免混淆）
}  // namespace rpc_method
```

三条约定：

1. **请求和通知各自一套表**：`register_method` 与 `register_notification` 分开，
   号可以重号但不建议，推荐请求用 `1..99`、通知用 `100..199`；
2. **只增不改**：已经发布的方法号不要改语义；语义变了就加新号，老号保留一段时间；
3. **两端共用一份头文件**：方法号写在同一个头里，避免手抄数字对不上。

### 7.2 能力协商：HELLO 握手

建连后双方各发一帧 `HELLO`，里面是：

```text
magic "SERV" + 协议版本（当前 3） + 本端支持的 method id 列表 + notification id 列表
```

由此得到两个行为：

- **协议版本不一致直接断开**（不是降级，也不是兼容模式）；
- **调用前能力校验**：对端不支持某个方法号时，`request` 不会发出去，而是立刻回调
  `Status::UNIMPLEMENTED`——所以"方法号写错"通常表现为"立刻失败"，不是超时。

`register_method` / `register_notification` 之后会重发 HELLO 刷新能力表，所以理论上
可以在 loop 启动后注册；但建议**在 `start()` / `connect_async()` 之前注册完**，
避免"对端还没收到新能力表就被调用"的窗口。

### 7.3 在飞请求与超时

同一个方法号**同时只允许一个在飞请求**，规则来自 `Peer::request`：

| 情况 | 结果 |
|---|---|
| 连接未建立 / 未 ready | 立即回调 `UNAVAILABLE` |
| 对端能力表没有这个方法 | 立即回调 `UNIMPLEMENTED` |
| 同一方法已有在飞请求，`replace_inflight=false` | 立即回调 `BUSY` |
| 同一方法已有在飞请求，`replace_inflight=true` | 旧请求回调 `CANCELLED`，新请求发出 |
| 在飞数超过 `setup_max_inflight` | 立即回调 `RESOURCE_EXHAUSTED` |
| 超过请求 timeout | 回调 `DEADLINE_EXCEEDED`；**迟到的响应会被丢弃** |
| 连接断开 | 所有在飞请求回调 `CONNECTION_CLOSED` |

超时参数默认 3 秒，按业务改；对实时链路别把超时设得比控制周期还长。

### 7.4 状态码语义与设置

`serve::rpc::Status` 对齐 gRPC 语义。**rc18 起 handler 可以设置 status**：注册的回调
拿到的 `serve::Message& response` 已经是 RESPONSE 帧（sequence / method 由框架填好，
status 默认 `OK`），你只需要改 status 和 payload：

```cpp
server->register_method(
    1, [](const serve::Session_base::Ptr&, const serve::Message& request,
          serve::Message& response) {
        if (request.payload().empty()) {
            response.set_status(static_cast<std::uint32_t>(
                serve::rpc::Status::INVALID_ARGUMENT));
            return;                       // payload 留空
        }

        response.payload() = handle(request.payload());

        // 业务码直接用 >= 100 的值
        // response.set_status(static_cast<std::uint32_t>(serve::rpc::Status::USER) + 1);
    });
```

框架在 handler 返回后会强制设置 `kind = RESPONSE`、回填 `sequence` 和 `method`，
**但保留你设置的 status 和 payload**。handler 抛异常时，框架用
`HANDLER_ERROR` 覆盖整帧（payload 清空）。

客户端回调拿到的是完整 `serve::Message`：

```cpp
client->request(
    rpc_method::GET_STATE, payload,
    [](serve::Message response) {
        const auto status = static_cast<serve::rpc::Status>(response.status());
        switch (status) {
        case serve::rpc::Status::OK:
            handle_state(response.payload());
            break;
        case serve::rpc::Status::INVALID_ARGUMENT:
            handle_bad_request();
            break;
        default:
            if (response.status() >=
                static_cast<std::uint32_t>(serve::rpc::Status::USER))
                handle_business_error(response.status(), response.payload());
            else
                handle_transport_error(status);
            break;
        }
    },
    std::chrono::milliseconds{500});
```

状态码来源：

| 状态 | 谁产生 | 典型原因 |
|---|---|---|
| `OK` | 服务端 | handler 正常返回（默认值） |
| 业务码 `>= 100` | 服务端 handler | `response.set_status(Status::USER + n)` |
| `INVALID_ARGUMENT` 等 1..23 | 服务端 handler | 想复用框架语义时直接设 |
| `UNIMPLEMENTED` | 服务端框架 / 客户端能力校验 | 方法号没注册，或对端能力表里没有 |
| `HANDLER_ERROR` | 服务端框架 | handler 抛异常（整帧被覆盖，payload 清空） |
| `UNAVAILABLE` | 客户端框架 | 没连上、会话未 ready |
| `BUSY` | 客户端框架 | 同一方法已有在飞请求 |
| `RESOURCE_EXHAUSTED` | 客户端框架 | 超过 `max_inflight` |
| `DEADLINE_EXCEEDED` | 客户端框架 | 超时（迟到响应丢弃） |
| `CANCELLED` | 客户端框架 | 被 `replace_inflight` 顶掉 |
| `CONNECTION_CLOSED` | 客户端框架 | 断线 |

两个约定：

1. **`1..23` 是框架语义**：业务自定义码从 `Status::USER`（100）开始，避免和框架状态混淆；
2. **notification 没有回包**：`Notification_handler` 只有 `(session, const Message&)`，
   不能设 status；抛出的异常会被框架吞掉。

### 7.5 版本兼容实践

```text
1. 两端用同一版本 SDK（协议版本 3；不一致直接断开）
2. 方法号只增不改；语义变更用新号
3. 删除方法前，先用能力表探测对端是否还需要它
4. 跨机还要求同架构（帧头按本机字节序，不做转换）
5. 业务错误码用 `Status::USER + n`（>= 100），并写进文档，别让对端靠猜
```

---

## 8. 生命周期与线程规则

```text
1. Event_loop 先 start()（BACKGROUND），或前台手动驱动（FOREGROUND + run_for）
2. Server/Client 在任何线程构造都可以，但回调只在 loop 线程
3. 关闭顺序：client->disconnect() → client.reset() → server->stop() → server.reset() → loop.stop()
4. 需要等在飞请求完成：server->stop_graceful(timeout)
5. 不要在 loop 线程里销毁 Event_loop
```

`Message::MAX_PAYLOAD` 是 4MB：超过就别用 serve，走 Channel。

---

## 9. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| `start()` 失败，`address_error()` 非空 | IPC 名已被占用，或 TCP 端口被占 | 换地址；TCP 用 `0` 端口再读 `server->port()` |
| 请求一直没回调 | 方法号没注册、连接没建立、超时太短 | 检查 `register_method` 返回值与 `on_connected` |
| 回调里崩溃 | `Server`/`Client` 不是 `shared_ptr`，或已析构 | 用 `shared_ptr`，回调里 `weak_ptr::lock()` |
| 死锁/卡住 | 在 loop 线程里同步等另一个回调 | 不要在回调里阻塞等；用状态机或 `post()` |
| 想返回业务错误码 | 不知道该设 status 还是塞 payload | `response.set_status(Status::USER + n)`，payload 可选（7.4） |
| 大消息发不出去 | 超过 4MB 上限 | 改走 Channel |
| 跨机连不上，本机却正常 | 服务端绑了 `127.0.0.1`，或防火墙没放行 | 绑 `0.0.0.0` 并放行端口；先在回环上验证 |
| 对端进程已死但 `is_connected()` 仍为真 | 没开 keepalive | 两端 `setup_keepalive()` |
| 断线后请求永远挂着 | 没处理 `on_disconnected` | 重连或退出，并处理 `CONNECTION_CLOSED` |
| 调用立刻回 `UNIMPLEMENTED` | 方法号写错，或对端没注册（能力表里没有） | 核对方法号；确认两端注册顺序在 start 之前 |
| 调用立刻回 `BUSY` | 同一方法已有在飞请求 | 串行化；或改成 `replace_inflight`（旧的会 `CANCELLED`） |
| `request` 直接返回 false | 方法号传了 0，或没给回调 | 方法号从 1 开始；回调不能为空 |

---

## 10. 自检

- [ ] serve 传的是什么？为什么不能拿它搬图像？
- [ ] `Event_loop` 的两种模式分别什么时候用？
- [ ] 为什么 `Server` / `Client` 必须由 `shared_ptr` 托管？
- [ ] 回调在哪个线程执行？跨线程要怎么做？
- [ ] request 和 notify 的区别是什么？各自适合什么场景？
- [ ] 方法号为什么从 1 开始？"只增不改"解决什么问题？
- [ ] 对端不支持某个方法时，是超时还是立刻失败？为什么？
- [ ] 同一方法重复调用会发生什么？`replace_inflight` 改变了什么？
- [ ] 服务端 handler 怎么设置 status 和 payload？框架还会覆盖哪些字段？
- [ ] notification 的 handler 能设 status 吗？为什么？
- [ ] 同机为什么不用 TCP？跨机为什么必须配 keepalive？
- [ ] TCP 缺哪些安全能力？上线时怎么补？
- [ ] supervisor 的控制端点和 `application` 是什么关系？

上一课：[05_workset_and_shared.md](05_workset_and_shared.md) ｜ 排错：[99_faq.md](99_faq.md)
