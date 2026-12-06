# 第 3 课：多进程 —— supervisor、拓扑与客户端初始化

> 目标：看懂 `topology.json`，能把 supervisor 跑起来，用 `exec::initialize` + `exec::acquire_*`
> 写出能发/能收的客户端，并且遇到 attach 失败时知道查哪张表。
> 前置：[01_channel.md](01_channel.md)。第 2 课不是必须的，但建议先读。

---

## 1. 本章解决什么问题

第 1 课的 Channel 是进程内的。要跨进程，立刻冒出四个问题：

```text
1. 共享内存谁来建？什么时候删？
2. 谁决定一条 topic 能缓存多少条、每条多大？
3. 一条 topic 允许谁写、谁读？写者挂了槽位怎么回收？
4. 每个客户端怎么知道该连哪个地址？
```

如果每个业务进程各自建一块共享内存，就会变成：谁先启动谁建、参数各写一份、
退出了没人清理、僵尸共享内存越积越多。

Valley 的答案是把这些事收归一个进程：**supervisor**。它：

- 读 `topology.json`，一次性把所有共享内存、Channel、通知区域建好；
- 开一个控制端点（IPC，Windows 命名管道 / Linux UDS），等客户端来 attach；
- 分配 publisher / subscriber 槽位、记录指标、处理崩溃回收；
- 只有它退出时才销毁共享内存。

客户端只需要三步：

```cpp
exec::Initializer_options options;
options.application = "my-app";          // 和拓扑里一致
options.client_name = "my-client";       // 本进程的控制面身份

if (!exec::initialize(options))          // 建 Broker、连 supervisor
    return 1;

auto publisher = exec::acquire_publisher("/sensor/imu");
```

---

## 2. 拓扑长什么样

一个最小可用的 `topology.json`：

```json
{
  "application": "my-app",
  "channel": [
    {
      "group": "/sensor",
      "subscriber": ["realtime"],
      "topic": [
        {"name": "/sensor/imu", "ring_size": 1024, "data_size": 4096}
      ]
    }
  ]
}
```

几个字段的含义：

| 字段 | 作用 | 备注 |
|---|---|---|
| `application` | 这一套拓扑的名字 | 决定控制端点地址；全链路必须一致 |
| `channel[].group` | topic 的逻辑分组 | 只是命名空间 |
| `channel[].subscriber` | 该组默认允许的订阅者名字 | topic 上的 `subscriber` 会覆盖它 |
| `topic[].name` | 一条 Channel 的名字 | 客户端用它 `acquire_*` |
| `topic[].ring_size` | 槽位数 | 默认 1024 |
| `topic[].data_size` | 每槽 payload 字节数 | 默认 0 = 只传 uint64；group 级也能设，topic 继承 |
| `topic[].subscriber_size` | 该 topic 的订阅槽位数 | 不写时按 subscriber 名单推导，上限 63 |

可选的顶层段落：

```jsonc
"shared":       [{"name": "param", "size": "512B"}],
"notification": [{"name": "FAULT", "event": ["安全带未系"]}],
"recorder":     [{"name": "R0", "bundle": [{"name": "B0", "topic": ["/sensor/imu"]}]}],
"workset":      [{"name": "control", "tasks": ["plan", "act"]}]
```

- `shared`：预分配的命名区域，供 `ipc::Synchronized<T>` 使用；
- `notification`：事件组，`event` 的顺序就是 `Event` 的位下标；
- `recorder`：supervisor 只为每个 bundle 生成唤醒用的 notification（命名 `<recorder>-<bundle>`），
  MCAP 文件仍由你自己的 `data::Recorder` 写；
- `workset`：任务集名字与 task 名单，客户端用 `exec::acquire_workset_executor` / `acquire_task` 拿。

完整可运行的例子在 SDK 仓库：

```text
D:\projects\valley-sdk\examples\valley_drive\topology.json
```

它定义了 6 路 sensor topic（相机 2MB/帧、IMU 4KB、LiDAR 64KB）、两个订阅者
（`realtime`、`recorder`）、一块 `param` 共享区和一组 `FAULT` 事件。

### endpoint 是算出来的，不是配出来的

| 平台 | 地址 |
|---|---|
| Windows | `ipc://vIPC-CHN-<application>` |
| Linux | `ipc:///tmp/vIPC-CHN-<application>.sock` |

所以客户端**不需要写地址**，只要 `application` 对得上。Linux 上如果改了
`--socket-dir`，supervisor 和所有客户端都要传同一个值。

---

## 3. 动手：先不写代码，把拓扑跑起来

### 3.1 校验配置

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
$TOPO = 'D:\projects\valley-sdk\examples\valley_drive\topology.json'

& "$SDK\bin\supervisor.exe" --check-config --config $TOPO
```

预期输出形如：

```text
application=valley-drive
endpoint=ipc://vIPC-CHN-valley-drive
socket_dir=/tmp
groups=1
topics=6
shared=1
notifications=1
recorders=0
```

`socket_dir` 只在 POSIX 下有意义，Windows 上忽略即可。重点看 `endpoint`（客户端要连的地址）
和 `topics` 两个数字对不对。

`--check-config` 只校验并打印摘要，不启动。**改完拓扑先跑这一步**，比后面 attach 失败再来
猜要快得多。返回非 0 就是配置有错，先修配置。

### 3.2 启动 supervisor

新开一个终端（这个窗口要一直开着）：

```powershell
$SDK  = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
$TOPO = 'D:\projects\valley-sdk\examples\valley_drive\topology.json'

$env:PATH = "$SDK\bin;$env:PATH"
supervisor --config $TOPO
```

它在做的事：

```text
读拓扑 → 建共享内存 → 建每条 topic 的 Channel → 开控制端点 → 等客户端
```

### 3.3 用 monitor 看一眼

再开一个终端：

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
$env:PATH = "$SDK\bin;$env:PATH"
monitor --application valley-drive --once
```

`--once` 打印一次快照就退出，适合脚本和 CI；不加它会进交互界面（需要终端支持）。

此时还没有业务客户端，所以你会看到 topic 存在、publisher/subscriber 都是空的。
只要 monitor 能连上，就说明控制端点和拓扑都已经建好了。

### 3.4 收尾顺序

```text
先停客户端（它们会 detach），最后停 supervisor（Ctrl+C）
```

supervisor 是共享内存的 owner，它一退出，还没退出的客户端会 attach/读写失败。
反过来，客户端没退干净时 supervisor 也能停，只是会打印回收信息。

Linux 上默认启用主备：第一个 supervisor 是 active，第二个是 standby。只要单实例就加
`--no-ha`。

---

## 4. attach 时序：从 acquire 到能收发

`exec::acquire_publisher("/sensor/imu")` 这一行背后，是一次控制面请求 + 一次共享内存映射。
把它拆开看，出问题时你就知道该查哪一段。

> 对外 API 只有 `exec/initializer.h`：`exec::initialize()` + `exec::acquire_*()`。
> 时序图里的 **Broker 是内部实现**（`valley/exec/src/broker/`），不对外安装，也不该被 include。

### 4.1 时序图

```text
  caller          Broker(内部)           serve::Client        supervisor
    |               |                        |                   |
    | acquire_*()   |                        |                   |
    |-------------->|                        |                   |
    |               | (1) 缓存命中？是 → 直接返回，不发 RPC
    |               | (2) ensure_topic()     |                   |
    |               |----------------------->| (3) connect(endpoint)
    |               |                        |------------------>|
    |               |                        | (4) Attach_request
    |               |                        |     role/topic/name/client
    |               |                        |------------------>|
    |               |                        |                   | (5) 校验：
    |               |                        |                   |     topic 存在？
    |               |                        |                   |     名字在白名单？
    |               |                        |                   |     client 重复？
    |               |                        |                   |     槽位还有？
    |               |                        | (6) Attach_response
    |               |                        |<------------------|
    |               | (7) result != OK → 重试 / 失败
    |               | (8) open(shm_name) → find(region) → Channel::attach
    |               | (9) 缓存 topic → {Channel, epoch, subscriber_index}
    |<--------------|                        |                   |
    | Publisher /   |                        |                   |
    | Subscriber    |                        |                   |
```

### 4.2 九步各做什么

| 步 | 动作 | 说明 |
|---|---|---|
| 1 | 查 Broker 缓存 | 同一 topic 同角色第二次 `acquire_*` **不发 RPC**，直接返回 |
| 2 | `ensure_topic()` | 只有缓存未命中（或控制连接断了）才走后面几步 |
| 3 | 连控制端点 | `ipc://vIPC-CHN-<application>`；连不上就换下一个地址 |
| 4 | 发 `Attach_request` | 带 role（写/读）、topic、subscriber 名、**client 身份**；subscriber 名要和拓扑白名单一致 |
| 5 | supervisor 校验 | topic 是否存在、名字是否在白名单、client 是否重复、publisher/subscriber 槽位是否还有 |
| 6 | 回 `Attach_response` | 含 `result`、`token`（控制面 session 标识）、`ring_size`、`payload_size`、`shm_name`、`region_name`、`subscriber_index`、`epoch` |
| 7 | 判结果 | 非 OK 就按下一节的错误码表处理 |
| 8 | 映射共享内存 | 打开 `shm_name`，找到 `region_name`（通常是 `data`），`Channel::attach` 绑定 |
| 9 | 写缓存 | 之后这个进程里这条 topic 的读写都走缓存，不再问 supervisor |

**第 8 步之后才真正"能用"**：attach 成功只代表身份拿到了，映射失败照样 publish 不了。

### 4.3 成功后手里有什么

| 拿到 | 用途 | 注意 |
|---|---|---|
| 映射后的 `ipc::Channel` | 被 `exec::Publisher` / `exec::Subscriber` 包着用 | 进程内缓存，后续 `acquire_*` 复用 |
| 写者槽位（`ipc::Publisher`） | `publish` / `acquire_chunk` | 同一 topic 只能有一个；析构即归还 |
| `token` | 控制面 session 标识 | 不是写者身份；写者身份由 publisher 槽位保证 |
| `subscriber_index` | 稳定订阅槽位 | 与拓扑里 subscriber 名单的位置对应 |
| `epoch` | supervisor 的纪元（HA 切换或重启会变） | 变了说明控制面换了一代，旧句柄要重新拿 |
| `ring_size` / `payload_size` | 一致性校验 | 与本地预期不符时应当作不兼容 |

### 4.4 重试与超时：不会无限等

```text
单次 attach 超时：默认 2s；配了 acquire_timeout 时取 acquire_timeout / 3
每次 acquire 内部尝试：3 次，间隔 20ms
acquire_timeout 默认 0 = fail fast，不额外重试
多地址：某个地址回 UNKNOWN_TOPIC 时，自动试下一个地址
```

这几条决定了 attach 失败是**有界**的——你会拿到一个空指针，而不是卡死在那里。
所以 `acquire_*` 返回空时要立刻报错退出，不要静默重试一整天。

### 4.5 什么时候会重新 attach

```text
缓存命中         → 不发 RPC（绝大多数循环里的 acquire 都是这种）
控制连接断开     → 重连后重新 attach，另一个角色也重新注册
supervisor 重启  → epoch 变化；新的 acquire 会重新 attach
```

反过来：**改拓扑不会热更新**。`ring_size`、payload 大小、subscriber 名单都是 supervisor
启动时定死的，改完必须重启 supervisor，客户端也要重新 attach。

---

## 5. 写一个客户端：exec::initialize + exec::acquire_*

### 5.1 发布端

```cpp
#include "exec/initializer.h"

#include <cstdint>
#include <cstdio>

struct Imu_sample
{
    std::uint64_t time_ns = 0;
    double accel[3]{};
};

int main()
{
    exec::Initializer_options options;
    options.mode = exec::Model::BROKER;        // 只做客户端
    options.application = "valley-drive";      // 必须和拓扑一致
    options.client_name = "publisher";         // 控制面身份

    if (!exec::initialize(options)) {
        std::fprintf(stderr, "initialize failed\n");
        return 1;
    }

    auto publisher = exec::acquire_publisher("/sensor/imu");
    if (!publisher || !publisher->valid()) {
        std::fprintf(stderr, "acquire_publisher failed\n");
        return 1;
    }

    for (int i = 0; i < 100; ++i) {
        Imu_sample sample;
        sample.time_ns = static_cast<std::uint64_t>(i);
        sample.accel[2] = 9.8;

        // 简单写法：一次拷贝；返回 false 表示这条没发出去
        if (!publisher->publish(&sample, sizeof sample))
            std::fprintf(stderr, "publish failed at %d\n", i);

        // 零拷贝写法（数据大时用）：
        //   auto chunk = publisher->acquire_chunk();
        //   std::memcpy(chunk->data(), &sample, sizeof sample);
        //   chunk->set_size(sizeof sample);
        //   publisher->publish(std::move(*chunk));
    }

    return 0;   // 没有公开的 shutdown，进程退出即释放
}
```

### 5.2 订阅端（pull 模式）

rc15 起 Broker 不再托管读取线程；rc17 起读端统一是 `exec::Subscriber` 包装：
你拿到它、自己 `make_reader()` 循环读。`valid()`、`skip_to_latest()`、`channel()` 都在这一层。

```cpp
#include "exec/initializer.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

int main()
{
    exec::Initializer_options options;
    options.mode = exec::Model::BROKER;
    options.application = "valley-drive";
    options.client_name = "realtime";

    if (!exec::initialize(options))
        return 1;

    // 第二个参数是 subscriber 名，必须在拓扑的 subscriber 名单里
    auto subscriber = exec::acquire_subscriber("/sensor/imu", "realtime");
    if (!subscriber) {
        std::fprintf(stderr, "acquire_subscriber failed\n");
        return 1;
    }

    auto* reader = subscriber->make_reader();
    if (!reader)
        return 1;

    // 只想看新数据（跳过 ring 里的历史帧）时打开这一行：
    // subscriber->skip_to_latest();

    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds{5};
    unsigned long long count = 0;

    while (std::chrono::steady_clock::now() < deadline) {
        while (reader->try_read()) {
            // 这里可以 reader->payload() / payload_size() 读数据
            ++count;
            reader->unpin();          // 处理完必须放手
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
    }

    std::printf("received %llu\n", count);
    return 0;
}
```

四个必须理解的细节：

| 细节 | 说明 |
|---|---|
| `mode` | `BROKER` 只做客户端；`SUPERVISOR` 只跑服务；`BOTH` 同进程内起 supervisor + 客户端（写单进程 demo 最方便） |
| `client_name` | 控制面身份，重复会被 supervisor 拒绝（`DUPLICATE_CLIENT`）；它**不是**白名单名 |
| `acquire_subscriber` 的第二个参数 | subscriber 名，必须是拓扑里该 topic 的 subscriber 之一，否则 `NOT_SUBSCRIBED` |
| 一个订阅名同一时刻只能有一个 | 同一 `(topic, 名字)` 拿到第二个 pull Subscriber 会返回空；析构后可以重新拿 |

> 一个进程可以同时当 publisher 和 subscriber：同一个 initializer 上
> `acquire_publisher` + `acquire_subscriber` 即可，`client_name` 只有一个。
> `initialize()` 是幂等的，重复调用直接返回 true。

### 5.3 Broker 是内部实现（别再 include 它）

`exec/broker/broker.h` 在 `valley/exec/src/` 下，**不随安装包发布**。rc15 起它还删掉了：

```text
Broker 托管读取线程        set_handler / start / stop
Broker::Subscriber          acquire_subscriber_for_pull
broker::Publisher           （rc17 删除，改为 ipc::Publisher）
Publisher_lease             （rc17 删除，改为 ipc::Publisher）
initializer::acquire_channel（rc17 移除）
```

迁移对照：

| 旧写法（≤ rc14 / rc16） | 新写法（rc17） |
|---|---|
| `exec::broker::Broker::instance().start(opts)` | `exec::initialize({mode, application, client_name})` |
| `broker.acquire_publisher(topic)` | `exec::acquire_publisher(topic)`（返回 `exec::Publisher`） |
| `broker.acquire_subscriber(topic)` + `set_handler` / `start` | `exec::acquire_subscriber(topic, name)` + `make_reader()` 循环 |
| `broker.acquire_subscriber_for_pull(topic)` | 同上，统一为 `exec::acquire_subscriber` |
| `Channel::acquire_publisher()` 返回 `Publisher_lease` | 返回 `std::unique_ptr<ipc::Publisher>` |
| `broker.stop()` | 没有公开 API；进程退出即释放 |

### 5.4 编译并跑一遍完整链路

先给两个 cpp 配一个 CMake 工程（`exec` 会带出 `ipc` 和 `serve`）：

```cmake
cmake_minimum_required(VERSION 3.20)
project(valley_client LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(exec CONFIG REQUIRED)

add_executable(pub pub.cpp)
target_link_libraries(pub PRIVATE valley::exec)

add_executable(sub sub.cpp)
target_link_libraries(sub PRIVATE valley::exec)
```

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK"
cmake --build build --config Release
```

`valley_drive` 示例还在用旧接口（`exec/broker/broker.h` + `set_handler`），rc18 下不能直接当参考。
最稳的验证方式是自己起三个进程：

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
$TOPO = 'D:\projects\valley-sdk\examples\valley_drive\topology.json'

# 窗口 1：supervisor
$env:PATH = "$SDK\bin;$env:PATH"
supervisor --config $TOPO

# 窗口 2：订阅端（先起，避免漏掉前面的帧）
$env:PATH = "$SDK\bin;$env:PATH"
.\build\Release\sub.exe

# 窗口 3：发布端
$env:PATH = "$SDK\bin;$env:PATH"
.\build\Release\pub.exe

# 窗口 4（可选）：确认 attach 状态
monitor --application valley-drive --once
```

预期：`sub.exe` 每秒打印 `received N`，N 递增；`monitor` 里能看到该 topic 的
publisher/subscriber 都已 attach。

> `valley_drive` 的重度示例（相机/LiDAR/录制）依赖 `foxglove-messages` 和旧 Broker 接口，
> 正在迁移中；入门阶段不需要它，用上面三个进程验证足够。

---

## 6. attach 失败对照表

`acquire_*` 返回空、或日志里出现错误码时，按这张表查（来自 `docs/runbook.md`）：

| 错误 | 含义 | 处理 |
|---|---|---|
| `UNKNOWN_TOPIC` | 拓扑里没有这个 topic | 检查拼写，改完重新 `--check-config` 并重启 supervisor |
| `NOT_SUBSCRIBED` | `acquire_subscriber` 传的名字不在该 topic 的 subscriber 名单里 | 改第二个参数，或把名字加进拓扑 |
| `NO_PUBLISHER_SLOT` | 这条 topic 已经有写者了 | 确认是否有旧进程没退；一条 topic 只能有一个 publisher |
| `NO_SUBSCRIBER_SLOT` | 订阅槽位用完 | 加大拓扑里的 subscriber 列表 |
| `DUPLICATE_CLIENT` | 同一个 topic 上已有一个相同 `client_name` 的客户端 | 换 `client_name`，或先退掉重复的进程 |
| `BAD_REQUEST` | 字段非法（名字过长、payload 不合法） | 检查客户端版本和请求内容 |
| 连接失败 | endpoint 不对或 supervisor 没起 | 先确认 supervisor 在跑，再核对 `application` / `--socket-dir` |

排查顺序建议：

```text
1. supervisor 窗口有没有报错
2. supervisor --check-config 输出是否符合预期
3. 客户端和 supervisor 的 application 是不是同一个字符串
4. monitor --once 看该 topic 的 publisher/subscriber 是否 attach 上
5. 最后才怀疑代码
```

---

## 7. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| 客户端 attach 超时 | supervisor 没起，或 application 不一致 | 先起 supervisor；核对名字 |
| 拓扑改了但没生效 | 拓扑只在 supervisor 启动时读一次 | 改完重启 supervisor（客户端也要重连） |
| 收到数据但 `reader->payload_size()` 是 0 | payload 只走了 `publish(value)` 的 scalar 模式 | 用 `acquire_chunk` + `set_size`，或 `publish(data, size)` |
| `unpin()` 之后还用 `payload()` 指针 | 那块槽位随时会被覆盖 | 只在 pin 期间用，要留存就拷走 |
| 第二个 `acquire_subscriber` 返回空 | 同一 `(topic, subscriber 名)` 已有活跃 Subscriber | 先析构旧的，或换一个白名单里的名字 |
| 两个进程都报 publisher 失败 | 同一 topic 只允许一个写者 | 拆 topic，或只留一个写者 |
| 两个进程用同一个 `client_name` | 控制面拒绝重复 client | 每个进程给不同的 `client_name` |
| Windows 上服务端在跑但连不上 | 命名管道残留（上次没退干净） | 全部进程退掉，必要时重启；`monitor` 可先确认 |
| Linux 上第二个 supervisor 不接管 | HA 未启用 / 配置 hash 不一致 | 看 `--no-ha`；查看 `/run/dsh-channel/<app>/active.json` |

---

## 8. 自检

- [ ] `application` 改了以后，有几处要跟着改？
- [ ] 为什么客户端不需要配地址？
- [ ] `exec::initialize` 的 `mode` 三个值分别什么用途？
- [ ] `client_name` 和 `acquire_subscriber` 的第二个参数分别影响什么校验？
- [ ] `acquire_publisher()` 背后发了几条控制消息？第几步之后才算"能用"？
- [ ] 同一 topic 第二次 `acquire_*` 会不会再发 RPC？为什么？
- [ ] attach 最多等多久？超时后应该怎么处理？
- [ ] 一条 topic 能有两个 publisher 吗？为什么这么设计？
- [ ] 为什么读完必须 `unpin()`？不放手会怎样？
- [ ] supervisor 退出后，还在跑的客户端会怎样？
- [ ] 遇到 `NOT_SUBSCRIBED` 你先看哪两个地方？

下一课：[04_recording.md](04_recording.md)
