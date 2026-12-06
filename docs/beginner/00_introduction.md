# 第 0 课：Valley 是什么

> 这一课不写代码。读完你应该能用自己的话回答三个问题：
> Valley 解决什么问题？它由哪几块组成？一次数据从产生到落盘要经过谁？

---

## 1. 一句话

**Valley 是面向“单机多进程实时系统”的通信与数据基础设施：用共享内存做数据面，
用一个叫 supervisor 的进程管拓扑和生命周期，再把数据录成 MCAP。**

把它拆开看是四件事：

```text
1. 数据面    共享内存里的 topic（ipc::Channel），单写多读，零拷贝，固定容量
2. 控制面    一个 supervisor 按 topology.json 建资源，客户端通过 IPC RPC 来 attach
3. 事件与同步 Event / Notification / Synchronized，用来表达"发生了"和"共享状态"
4. 录制与观测 Recorder 按 Trigger 窗口把数据写成 MCAP，monitor 看指标
```

当前版本 `1.0.0-rc18`，支持 Windows x86_64 与 Linux x86_64 / aarch64，**不支持 macOS**。
语言标准 C++17 封顶。源码是专有版权，二进制库可用于非商业研究与学习。

### 1.1 全景（上）：控制面

控制面只回答“谁被允许读写哪条 topic、现在状态如何”，**不搬运 payload**。

```text
+-- topology.json ------------------------------------------
|  application / channel / topic / shared / notification
+-----------------------------+-----------------------------
                              | supervisor 启动时读一次
                              v
+-- supervisor（一个进程）-----------------------------------
|  data region      每个 topic 一个环形缓冲
|  metrics region   计数器，供 monitor 读取
|  serve endpoint   控制面端点 ipc://vIPC-CHN-<application>
+--------+---------------------+---------------------+------
         |                     |                     |
         | attach / stats      | attach / stats      | attach
         v                     v                     v
         publisher app         subscriber app        recorder app
         exec::Publisher       pull Subscriber       pull Subscriber

  monitor -- RPC: stats --> supervisor          （只读，不碰数据面）
```

### 1.2 全景（下）：数据面

数据面只回答“这条 topic 现在写到哪、读到哪”，**只有读写两端参与**。

```text
+-- publisher app ------------------------------------------
|  exec::Publisher
+--------+--------------------------------------------------
         | write（直接写共享内存，不经过 supervisor）
         v
+-- data region --------------------------------------------
|  /sensor/imu            ring_size x payload_size
|  /sensor/camera_front   ring_size x payload_size
+--------+-----------------------------+--------------------
         | read                        | pull
         v                             v
         subscriber app                recorder app
         (handler 回调)                (→ MCAP + manifest)
```

两张图唯一的交点是 attach：**控制面把 `shm_name` / `region` 告诉客户端，之后数据面自己跑**。
所以 supervisor 再忙也压不垮数据通路，反过来数据再大也不会挤占控制面。

---

## 2. 它不是什么

初学者最容易带着别的中间件的预期进来，先排除三个误解：

| 误解 | 事实 |
|---|---|
| “它像 MQ / Kafka 那样是个消息队列服务” | 没有 broker 转发、没有持久化队列、没有消费组。数据直接在共享内存里，supervisor 不经手 |
| “它像 ROS 2 那样能跨机、能自动发现节点” | 数据面**只在单机内**；连接靠 `application` 名，没有发现协议；跨机只有 TCP 控制面 |
| “它是个序列化框架” | 它**不管**消息内容。payload 里放什么、怎么编码，是你和订阅者之间的约定 |

反过来说，它擅长的是别的东西：

```text
固定拓扑 + 大块数据 + 低延迟 + 要能录下来复盘
```

---

## 3. 为什么需要它

四个非常具体的场景，就是 Valley 存在的理由。

### 场景 A：2MB 一帧的相机，三个进程都要看

朴素做法是 socket 广播：发一次 memcpy，收再 memcpy，还要定序列化格式。
10 路 30Hz 的相机，光拷贝就吃掉大量 CPU，延迟还会随负载抖动。

共享内存做法：写者写一次，读者各读各的。**一次拷贝都不做**（写的时候直接写进共享区）。
代价是：写者必须知道有几个读者、缓冲区多大、满了怎么办——这些就是 Valley 的 `ring_size`、
`subscriber_size`、pin/dropped 那套机制。

### 场景 B：订阅者慢了，不能拖垮发布者

实时系统里最怕“一个慢消费者把生产者卡住”。Valley 的选择是**让慢的一方自己丢帧**：
写者永远只覆盖最旧的槽位，读者的 `dropped` 计数上涨，但写者不受影响。

### 场景 C：出事以后要能回放

“刚才那一下为什么丢帧”光看日志回答不了。需要把某个时间窗内的原始数据完整存下来，
还能按时间轴重放。这就是 Trigger（时间窗）+ Recorder（拉取）+ MCAP（容器）这条链路。

### 场景 D：进程挂了要有确定行为

共享内存里一把锁，持锁进程被 kill 了怎么办？Valley 用 `Robust_mutex` + `Synchronized<T>`
的 `repair` 回调，把“锁主已死”变成一个可处理的状态，而不是整个系统卡死。

这四件事单独做都不难，难的是**一起做且互相不打架**：谁建共享内存、谁清理、槽位怎么回收、
指标怎么暴露、主备怎么切。Valley 把这些收进一个组件里统一解决。

---

## 4. 分层：四层 + 依赖方向

### 4.1 分层图

```text
+-- L4 应用层 -----------------------------------------------
|  supervisor          monitor            你的业务进程
|  常驻服务            终端监控           publisher / subscriber
+------------------------------------------------------------
+-- L3 业务基础层 -------------------------------------------
|  exec                data               storage
|  Cyclic_task          Trigger            MCAP writer
|  Workset              Recorder           protobuf writer
|  Supervisor / Broker(内部)  metrics
+------------------------------------------------------------
+-- L2 通信层 -----------------------------------------------
|  ipc                                  serve
|  Channel / Reader / Chunk              Event_loop / Server
|  Event / Notification / Synchronized   Client / RPC / TCP / IPC
+------------------------------------------------------------
+-- L1 平台与基础设施层 -------------------------------------
|  shm        base             time      OS / 第三方
|  共享内存    log / 分配器     时钟      asio / mcap / FTXUI
+------------------------------------------------------------
```

给初学者的记法：**你的代码站在 L4，往下最多碰 L2 和 L3**（`ipc` 原语 + `exec`/`data` 门面）；
L1 是 Valley 自己的事，不用管。

层与层之间的箭头只有一个方向：**上层依赖下层，下层不知道上层存在**。
所以你可以只链 `ipc` 写一个几十行的小工具，不需要把 supervisor 或录制那一套拖进来。

### 4.2 模块依赖（谁包含谁）

分层图回答“你我他”，这张图回答“编译时谁需要谁”。箭头方向 = 依赖方向。

```text
tools/supervisor
├── exec
│   ├── ipc ──▶ shm（内部实现，随 ipc 一起编译）
│   ├── serve ──▶ asio
│   └── base
├── serve
└── base

tools/monitor
├── ui ──▶ FTXUI
├── exec
└── serve

你的业务进程
├── exec（initialize / acquire_* / Publisher / Task）
├── data（Recorder）──▶ storage_mcap ──▶ mcap
├── ipc ──▶ shm
└── serve（用 RPC 时）
```

三条实用结论：

1. **想用 Channel，只需要 `find_package(ipc)`**，不会把 asio、mcap、FTXUI 拖进来；
2. 想用 `exec::initialize` / Publisher 就再链 `exec`，它会带出 `ipc` 和 `serve`；
3. 录制要额外链 `data`（它带出 `storage_mcap`），所以录制依赖 mcap，数据面并不依赖。

---

## 5. 一次数据的完整生命周期

这是整份指南最重要的一张图。每一步都标了“失败时看哪里”。

```text
① 启动 supervisor
   supervisor --config topology.json
     解析拓扑 → 建 data region（每个 topic 一个 ipc::Channel）
              → 建 metrics region
              → 开 serve 端点（Windows 命名管道 / Linux UDS）
   失败看：--check-config

② 客户端启动
   exec::initialize({mode=BROKER, application, client_name})
     保存地址、起后台事件循环
   失败看：application 是否与 supervisor 一致

③ 申请 topic
   exec::acquire_publisher("/sensor/imu")
   exec::acquire_subscriber("/sensor/imu", "realtime")
     向 supervisor 发 Attach_request（带 client 身份）
   失败看：第 3 课的错误码表；九步时序见第 3 课第 4 节

④ 分配身份
   supervisor 返回 shm_name / region / token / subscriber_index / epoch
     publisher  → 唯一写者槽位（同一个 topic 只能有一个）
     subscriber → 拓扑里预留的稳定槽位
   失败看：NO_PUBLISHER_SLOT / NOT_SUBSCRIBED / DUPLICATE_CLIENT

⑤ 映射
   ipc::Channel::attach(region, size)
     Broker 缓存 topic → Channel，后续 acquire_* 直接复用

⑥ 运行
   publish()   写共享内存槽位，原子推进 write_index   ← 数据面，不过 supervisor
   try_read()  读共享内存，推进自己的游标 → unpin()

⑦ 观测与录制
   monitor   读 metrics region + RPC 统计
   Recorder  pull 订阅 → Trigger 窗口 → MCAP + manifest

⑧ 退出
   客户端 detach；supervisor 最后退出并销毁共享内存
```

三个必须记住的边界：

```text
数据面 = 共享内存，只有读写两端参与
控制面 = serve RPC，只传 attach / stats / report / 恢复，不传 payload
任何 payload 都不经过 supervisor 进程
```

### 5.1 框架视角：一次 publish 的调用栈

生命周期图回答“谁在什么时候做什么”，这张图回答“一次 publish 在代码里穿过哪几层”。

```text
你的代码
  publisher.publish(&sample, sizeof sample)
        |
        v
exec::Publisher::publish                  L3 业务基础层
  查 topic 缓存拿到这条 Channel
        |
        v
ipc::Channel::acquire_chunk()             L2 通信层
  预留一个槽位（不拷贝，只给地址）
        |
        v
memcpy 到共享内存 + set_size + publish    ← 唯一一次数据拷贝
        |
        v
shm 里的 ring buffer                       L1 基础设施层
  write_index 原子加一，订阅者立即可见
        |
        v
ipc::Channel::Reader::try_read()          订阅者侧
  -> payload() / payload_size()
  -> unpin()                              处理完才允许被覆盖
        |
        v
handler 回调 / Recorder 拉取写 MCAP        你的业务 / L3 data
```

看这张图能得出两个性能结论：

1. **一条消息只拷一次**（publisher 写进共享内存那一次），订阅者读的是同一块内存；
2. 主干上没有锁、没有队列、没有内存分配——`dropped` 计数是唯一的“背压”信号。

---

## 6. 六个角色

| 角色 | 职责 | 明确不负责 |
|---|---|---|
| `supervisor` | 配置、共享内存、建 Channel、attach、统计、恢复 | 消息内容、录制策略 |
| `exec::initialize` / `Broker` | 进程级门面：初始化、attach、Channel 缓存（Broker 是内部实现） | 数据转发、业务编解码 |
| `exec::Publisher`（内层 `ipc::Publisher`） | 写 Channel，持有写者槽位 | 关心有多少订阅者 |
| `exec::Subscriber` | 读 Channel、维护游标、统计丢弃 | 控制面注册 |
| `data::Recorder` | Trigger 窗口、拉取消息、写 MCAP/manifest | 进程管理 |
| `monitor` | 读 supervisor 统计与共享 metrics | 修改系统状态 |

注意 `Publisher` / `Subscriber` 不是进程，是进程里的对象。**进程只有两类**：
supervisor（1 个）和业务/监控进程（N 个）。

公开代码里你只会写 `exec::initialize()` + `exec::acquire_*()`，拿到的是
`exec::Publisher` / `exec::Subscriber` 这两个包装；`ipc::Publisher` 是内层角色视图，
`exec::broker::Broker` 属于 `src/`，不对外安装。

---

## 7. 模块地图

先按“你需不需要直接碰”把模块分成三堆，再看下面的逐模块表：

```text
+-- 你会直接写成对象的 -------------------------------------
|  exec::initialize    exec::acquire_*      exec::Publisher
|  exec::Subscriber    exec::Task           exec::Workset_executor
|  data::Recorder      data::Trigger        data::Topic
|  ipc::Channel        ipc::Publisher       ipc::Event
|  ipc::Notification   ipc::Synchronized    ipc::Workset
+------------------------------------------------------------
+-- 你在命令行启动的 ----------------------------------------
|  supervisor（服务）   monitor（终端监控）   valley_drive（示例）
+------------------------------------------------------------
+-- 你几乎不直接碰、但会在链路里出现的 ----------------------
|  shm      共享内存和管理保护页        → 由 supervisor 创建
|  serve    事件循环 / RPC / 传输       → 由 Broker 和 supervisor 使用
|  storage  MCAP / protobuf 写入        → 由 Recorder 使用
|  base     日志 / 字符串 / 分配器      → 各处打日志时用 vINFO
|  time     UTC / steady / session 时间 → 时间戳来源
+------------------------------------------------------------
```

逐模块对照（公开头 + 对应课程）：

| 模块 | 提供什么 | 你会用到的公开头 | 对应课程 |
|---|---|---|---|
| `valley/base` | 日志、固定容量字符串、对齐分配器 | `base/log/log.h` | — |
| `valley/time` | UTC / steady / session 时间 | `time/time.h` | — |
| `valley/shm` | 具名共享内存 + 保护页 | 不对外安装（内部实现） | 第 1 课背景 |
| `valley/ipc` | Channel、Publisher、Event、Notification、Synchronized、Seqlock、Workset | `ipc/channel.h`、`ipc/publisher.h`、`ipc/event.h`、`ipc/seqlock.hpp`、`ipc/workset.hpp` | 第 1、2、5 课 |
| `valley/serve` | 事件循环、IPC/TCP、RPC | `serve/serve.h`、`serve/address.h` | 第 3、6 课（控制面） |
| `valley/exec` | initializer（`initialize` / `acquire_*` / `create_shared` / `create_seqlock`）、Publisher、Workset_executor、Task | `exec/initializer.h`、`exec/workset_runtime.hpp` | 第 3、5 课 |
| `valley/data` | Recorder、Trigger、Sink、metrics | `data/recorder.h`、`data/trigger.h` | 第 4 课 |
| `valley/storage` | MCAP / protobuf 写入 | `storage/mcap_writer.h` | 第 4 课（间接） |
| `tools/supervisor` | 拓扑、Channel 服务、Linux 主备 | 可执行文件 | 第 3 课 |
| `tools/monitor` | FTXUI 终端监控 | 可执行文件 | 第 3 课 |

各模块可以独立 `find_package`，不需要拉一个“总包”：

```cmake
find_package(ipc CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE valley::ipc)
```

---

## 8. 部署形态

安装包（`valley-1.0.0-rc18-<platform>`）里是：

```text
bin/      supervisor、monitor 和所有动态库（ipc.dll / libipc.so …）
lib/      导入库 + lib/cmake/ 下的 find_package 配置
include/  公开头（base / time / ipc / serve / exec / data / storage）
share/    许可证与第三方声明
```

一个典型部署是这样的：

```text
机器
├── supervisor.exe --config topology.json     ← 常驻，唯一
├── camera_publisher.exe                      ← 1 个写者/topic
├── planner.exe                               ← 订阅 + 再发布
├── recorder.exe                              ← pull 订阅 + 写盘
└── monitor.exe --application <app>           ← 只读观测
```

### 8.1 所有权：谁建、谁映射、谁销毁

```text
supervisor（唯一 owner）
├── data region        所有 topic 的 ring buffer 都在这块里
├── metrics region     计数与状态，monitor 读它
└── control endpoint   命名管道 / UDS
        |
        | attach 时下发 shm_name + region_name
        v
业务进程（只持有映射，不是 owner）
├── Broker 缓存        topic -> Channel
├── Publisher          写槽位，推进 write_index
└── Subscriber         读槽位，推进自己的游标

supervisor 退出（唯一 owner 死亡）
        |
        v
data region 被销毁
        |
        v
还在跑的客户端：读写失败，必须重启或重新 attach
```

所以启停顺序是死的：**先起 supervisor，后起客户端；先停客户端，最后停 supervisor**。
客户端崩溃不会带走共享内存，supervisor 会回收它的槽位；反过来 supervisor 崩溃/重启，
客户端必须重新 attach（第 3 课第 4 节）。

拓扑里写了哪些 topic，运行时就只有哪些；**不能运行期加 topic**——这是有意为之的取舍。

---

## 9. 六条不变量（理解的钥匙）

这六条在 `docs/architecture.md` 里叫“不变量”，违反其中任何一条都会出现“看起来能跑但结果是错的”：

```text
1. 一个 supervisor 一个控制端点；端点由 application 派生，group 只是配置分组
2. 一块数据共享内存承载所有 topic；topic 名同时是 region 名，必须全局唯一
3. 一个客户进程一个 Broker（由 `exec::initialize` 创建）；Broker 缓存 topic → Channel
4. 数据面不经过 serve；serve 只承载控制消息
5. 固定拓扑：topic、ring_size、payload_size、subscriber 配额在启动时确定
6. Linux 下同一 application 同一时刻最多一个 active supervisor
```

第 5 条最容易被新手忽视：改 `ring_size` 之后**必须重启 supervisor**，老客户端也得重连。

---

## 10. 它不做什么（非目标）

明确写出来的非目标，比能力列表更能说明一个系统的定位：

| 非目标 | 含义 |
|---|---|
| 跨机数据面 | 跨机只有 TCP 控制面，没有远程共享内存 |
| 服务发现 / 动态扩缩容 | 没有注册中心，连接靠 `application` 名 |
| TLS / HTTP / 鉴权 | TCP 只适合可信网络 |
| 业务序列化框架 | 消息编码由使用方决定 |
| 进程监控 / 自动重启 / 编排 | supervisor 管拓扑，不负责拉起你的业务进程 |
| macOS | 不支持 |
| 运行期修改拓扑 | 改拓扑 = 重启 supervisor |

看到这些不要觉得“功能少”——它们换来的是**确定性**：固定内存、固定布局、可预测的延迟。

---

## 11. 和常见方案比

| 方案 | 跨机 | 延迟 | 大数据 | 录制/回放 | 你还要自己做的 |
|---|---|---|---|---|---|
| **Valley** | 数据面不支持 | 共享内存级 | 原生支持（2MB/帧无压力） | 内置 MCAP + Trigger | 消息编码、业务逻辑 |
| ROS 2 | 支持 | 取决于 DDS 配置 | 一般，拷贝和序列化多 | rosbag | 基本不用 |
| ZeroMQ / nanomsg | 支持 | 低 | 一般，需要自己共享内存 | 无 | 生命周期、录制、指标 |
| 自建 shm + 环形队列 | 不支持 | 最低 | 看实现 | 无 | attach 协议、崩溃回收、主备、监控 |

一句话：**Valley 用“只做单机 + 固定拓扑”，换来大数据和确定延迟上的优势**。
如果你的系统要跨机、要动态发现节点，它不合适；如果是单机多进程的传感器/算法流水线，
它正好。

> 和 Apollo Cyber RT 的逐项对比（定位、数据面、调度、录制、迁移对照、选型清单）
> 单独成文：[07_compare_cyber_rt.md](07_compare_cyber_rt.md)。

---

## 12. 从这里开始

```text
第 1 课  Channel          ← 数据怎么流动（先跑通，再理解游标和 pin）
第 2 课  Event/Sync       ← 状态变化怎么通知、共享状态怎么加锁
第 3 课  多进程           ← topology + supervisor + exec::initialize，第一次看到多进程协作
第 4 课  录制             ← Trigger + Recorder + MCAP，事后复盘
第 5 课  Workset/shared   ← 任务编排（executor/task）与 shared 区域
第 6 课  serve            ← 控制面 RPC（Event_loop + Server/Client）
```

### 12.1 本课六张图，各回答一个问题

| 图 | 位置 | 回答 |
|---|---|---|
| 控制面全景 | §1.1 | 谁向 supervisor 申请权限、谁看统计 |
| 数据面全景 | §1.2 | payload 从哪来、到哪去、经不经过 supervisor |
| 分层图 | §4.1 | 我写的代码在哪一层、能往下碰几层 |
| 依赖图 | §4.2 | 想用某个功能要链哪个模块、会不会拖进一堆依赖 |
| 调用栈 | §5.1 | 一次 `publish` 在代码里穿过哪几层、拷了几次 |
| 所有权图 | §8.1 | 谁建共享内存、谁只是映射、谁负责销毁 |

读下一课之前，试着回答：

- [ ] Valley 的数据面和控制面分别走什么通道？为什么这样分？
- [ ] 你写的业务代码在哪一层？它不应该依赖哪一层？
- [ ] 只链 `valley::ipc` 会不会把 asio / mcap 拖进来？为什么？
- [ ] 一个 topic 能不能有两个 publisher？为什么？
- [ ] 为什么改 `ring_size` 必须重启 supervisor？
- [ ] 如果业务需要跨机传输，Valley 能提供什么、不能提供什么？

下一课：[01_channel.md](01_channel.md)
