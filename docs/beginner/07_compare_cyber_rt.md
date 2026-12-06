# 附录：Valley 与 Cyber RT 对比

> 面向两类读者：正在评估中间件选型的架构/测试人员，以及从 Apollo Cyber RT 迁移到 Valley
> （或反过来）的开发者。
>
> Cyber RT 指 Apollo 的自动驾驶中间件，随 Apollo 版本（6～9）在传输实现、调度器、工具上有差异；
> 本文按通行实现比较，细节以你实际使用的 Apollo 版本为准。
> Valley 是通用基础设施，Cyber RT 是带业务生态的整车中间件，定位不同，不存在谁"更好"。

---

## 1. 一句话定位

```text
Cyber RT = 自动驾驶整车中间件：通信 + 调度 + 组件模型 + 录制/监控工具 + Apollo 业务生态
Valley   = 单机多进程通信/录制基础设施：数据面、控制面、录制，不带业务模块
```

## 2. 逐项对比

| 维度 | Valley | Cyber RT |
|---|---|---|
| 定位 | 单机多进程通信 + 录制基础设施 | 自动驾驶中间件（通信 + 调度 + 组件 + 工具链） |
| 拓扑 | `topology.json` 固定，supervisor 启动时建好 | DAG 文件声明组件/channel，运行期按需创建 |
| 发现 | 无发现，`application` → endpoint | RTPS 发现，支持 QoS |
| 数据面 | 共享内存 ring，**原始字节、不序列化** | 同机 shm + 跨机 RTPS，**protobuf 序列化** |
| 消息类型 | 你自己定（schema 只写进 MCAP） | `.proto` 生成的消息类，强类型 |
| 跨机 | 数据面不支持（只有 TCP 控制面） | 支持 |
| 平台 | Windows + Linux | Linux（Apollo Docker）为主 |
| 语言 | C++17 | C++（随版本），有 Python 接口 |
| 调度 | `exec::Cyclic_task`（周期、spin、统计） | Cyber RT scheduler（classic/choreography、绑核/优先级）、Component 定时器 |
| 录制 | Recorder + Trigger 时间窗 → MCAP + manifest | `cyber_recorder` → `.record`，可 record/play |
| 监控 | `monitor`（FTXUI）+ 共享内存指标 | `cyber_monitor` |
| 控制面 | `serve` RPC（attach/stats/workset） | Service（基于 RTPS） |
| 生命周期 | supervisor 统一建/销毁，槽位回收、epoch fencing、Linux 主备 | 无中心节点，进程各自独立，没有回收/主备 |
| 构建 | CMake + Conan | Bazel（Apollo workspace） |
| 生态 | 无业务模块，只做基础设施 | 感知/规划/控制等现成模块 |

## 3. 数据面：序列化 vs 原始字节

```text
Cyber RT：业务对象 --protobuf 序列化--> shm/网络 --反序列化--> 业务对象
Valley  ：业务对象 --memcpy--> 共享内存槽位 --直接读--> 业务对象
```

Cyber RT 的同机 shm 传输省掉了网络栈，但**序列化和反序列化还在**；大帧（图像、点云）的
CPU 开销和延迟主要来自这里。Valley 不做序列化，代价是：

- payload 布局由使用方自己负责（没有 `.proto` 那层类型约束）；
- `data_size` 在拓扑里固定，运行期不扩容；
- 跨进程的两端必须约定同一套结构体布局。

## 4. 生命周期：无中心 vs supervisor

- **Cyber RT**：没有"全局管理员"，每个进程独立发布/订阅，谁先起谁后起靠发现机制；
  某个进程崩了，没有组件负责回收它的资源。
- **Valley**：supervisor 统一建/收共享内存、槽位和通知；客户端崩溃后槽位会被回收，
  Linux 下还有 active/standby。代价是拓扑固定，改配置要重启 supervisor。

## 5. 调度与实时性

| 能力 | Valley | Cyber RT |
|---|---|---|
| 周期任务 | `exec::Cyclic_task`（严格周期、尾部自旋、错失统计） | Component 定时器 + Scheduler |
| 绑核/优先级 | `Cyclic_task::thread_setup` 里自己设（见 `rt_guidelines.md`） | Scheduler 统一配置（classic/choreography） |
| 多任务编排 | `Workset`（executor 执行、Task 调度） | Component 图 + Scheduler |
| 端到端实时保障 | 固定拓扑 + 预分配，无运行期分配 | DDS QoS + 调度器配置 |

## 6. 录制与回放

| 项 | Valley | Cyber RT |
|---|---|---|
| 文件格式 | MCAP（Foxglove 可直接打开） | `.record`（Apollo 自有格式） |
| 触发方式 | Trigger 时间窗（前/后秒 + topic 列表） | 手动/脚本 record，窗口靠外部控制 |
| 产物 | MCAP + `manifest.json` | `.record` |
| 回放 | 用 Foxglove 或自写回放 | `cyber_recorder play` |
| 指标 | `written/dropped/pre_roll_truncated/late_triggers` | recorder 自身统计 |

## 7. 概念对照（迁移用）

| Cyber RT | Valley | 说明 |
|---|---|---|
| Node / Component | 一个进程（`exec::initialize`） | Valley 没有组件图，进程即部署单位 |
| Writer | `exec::Publisher` | 单写者 |
| Reader | `exec::Subscriber` + `Reader` | pull 模式 |
| Channel（topic） | topic（`topology.json`） | 名字即地址 |
| DAG 文件 | `topology.json` | Valley 全局一份 |
| `cyber_monitor` | `monitor` | 终端监控 |
| `cyber_recorder` | `data::Recorder` + Trigger | 写 MCAP |
| Service | `serve::Server` / `serve::Client` | RPC |
| Parameter | `shared` 区域 + `Synchronized` / `Seqlock` | 跨进程共享状态 |
| Scheduler | `Cyclic_task` / `Workset` | 周期与任务编排 |

## 8. 选型清单

| 你的情况 | 建议 |
|---|---|
| 已经有 Apollo / ROS 生态，需要跨机、需要现成感知规划模块 | Cyber RT |
| 自研单机实时系统，追求最低延迟、最大帧、零序列化 | Valley |
| 需要 Windows 支持 | Valley（Cyber RT 基本只在 Linux） |
| 需要动态增删节点、运行时发现 | Cyber RT（Valley 明确不支持） |
| 想要"一个配置文件管全局 + 统一录制/回放" | Valley（`topology.json` + Trigger/MCAP） |
| 团队已经在用 Bazel + protobuf 定义消息 | Cyber RT 更顺手 |

一句话判据：

```text
"跨机" 或 "动态拓扑" 只要有一个成立 → Valley 不合适
单机 + 固定拓扑 + 大数据 + 确定性延迟 → Cyber RT 的 DDS + 序列化是额外负担
```

两者也不是替代关系：Valley 可以作为"单机数据面 + 录制"嵌进更大的系统，
Cyber RT 则把通信、调度、模块、工具一起给你。

---

参考：Valley 的定位与边界见 [00_introduction.md](00_introduction.md)，
数据面细节见 [01_channel.md](01_channel.md)，录制见 [04_recording.md](04_recording.md)。
