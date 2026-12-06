# Valley 初学者指南

> 面向第一次接触 Valley 的开发者，默认你会写 C++17、用过 CMake，但没做过共享内存 IPC。
> 版本基线：`1.0.0-rc18`。rc18 新增了 `exec::create_shared` / `acquire_shared` /
> `create_seqlock` / `acquire_seqlock`（第 5 课 6.2、6.3）与 `ipc::Seqlock`。
> 如果你手上的 SDK 更早，这些接口不存在，请先用同版本的包；头与库必须同源，不要混用。
> 本指南和示例**只使用安装包里的公开头**，不依赖源码树或 `src/` 下的内部接口。

这套指南的目标不是把你变成 Valley 的维护者，而是让你在一天内具备三种能力：

```text
1. 在自己的 CMake 工程里用上 Valley（Channel / Event / Synchronized）
2. 看懂一个多进程拓扑，能启动 supervisor 并定位 attach 失败
3. 知道录制、监控、RPC 大致怎么接，以及该去读哪份设计文档
```

> **想先看“Valley 到底是什么”**：读 [00_introduction.md](00_introduction.md)。
> 那一课不写代码，用六张图讲清定位：控制面/数据面全景、四层分层、模块依赖、一次 publish
> 的调用栈、模块地图、共享内存所有权；再补上生命周期、不变量和能力边界。

---

## 1. 先建立正确的心智模型

Valley 解决的是**单机多进程实时系统**里的四件事：

| 需求 | 朴素做法 | 朴素做法的问题 | Valley 的做法 |
|---|---|---|---|
| 大数据广播 | TCP / 本地 socket | 每帧 memcpy + 序列化，延迟和 CPU 都浪费 | 共享内存环形 Channel，零拷贝 |
| 进程间"发生了某事" | 轮询标志位 | 空转烧 CPU 或延迟不可控 | Event / Notification（内核等待） |
| 共享参数、状态 | 各自复制一份 | 不一致、无锁保护 | Synchronized\<T\>（跨进程 robust mutex） |
| 事后复盘 | 边上边抓日志 | 无法按时间窗回放 | Recorder + Trigger → MCAP |

下面这张图请记住，后面每一课都会回到它：

```text
                +-------------------------------+
                |          supervisor           |  唯一的管理者：
                |  topology.json                |  读拓扑、建共享内存、
                |  Shared_memory + Channel      |  开控制端点、管 attach
                |  serve::Server (RPC)          |
                +---------------+---------------+
                                |  control plane: ipc://  (no payload)
        +-----------------------+------------------------+
        |                       |                        |
+-------v--------+     +--------v--------+      +--------v--------+
| publisher      |     | subscriber      |      | monitor         |
| Publisher      |     | pull Subscriber |      | metrics         |
+-------+--------+     +--------+--------+      +-----------------+
        |  data plane: shared memory
        +------------+-----------+
                     v
     +------------------------------------+
     | topics inside Shared_memory        |
     | /sensor/imu   /sensor/camera_front |
     +----------------+-------------------+
                      v
             recorder -> MCAP files
```

三个词先记住：

- **supervisor**：管理员。它按 `topology.json` 一次性把共享内存和 Channel 建好，进程退出才释放。
- **exec::initialize**：每个业务进程的入口。它建 Broker（内部）、连 supervisor；之后用
  `exec::acquire_publisher` / `exec::acquire_subscriber` 拿句柄。
- **Channel**：真正的数据管道。单写多读的环形缓冲，固定大小，运行期不扩容。

> 关键认识：**数据不经过 supervisor，也不经过 Broker 的事件循环**。Broker 只是帮你把共享内存
> 映射进本进程；真正的读写发生在 `ipc::Channel` 上。理解这一点，后面的性能数字才讲得通。

---

## 2. 你需要准备什么

| 项 | 要求 |
|---|---|
| 平台 | Windows x86_64 或 Linux x86_64 / aarch64；**不支持 macOS** |
| 编译器 | MSVC 2022 或 GCC/Clang，**C++17 封顶**，不能用 C++20 |
| CMake | ≥ 3.20（仓库用 3.31） |
| SDK | `valley-1.0.0-rc18-<platform>` 解压目录 |

指南里的命令统一用 `$SDK` 表示 SDK 根目录。本机（写这份指南的机器）是这样：

```text
D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64
```

**每开一个新终端都要重新设一次**：

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
```

Linux：

```bash
SDK=/path/to/valley-1.0.0-rc18-linux-x86_64
```

先确认 SDK 是完整的（应该有 `ipc.dll` / `libipc.so`）：

```powershell
Get-ChildItem "$SDK\bin" | Select-Object Name
Test-Path "$SDK\lib\cmake\ipc\ipcConfig.cmake"
```

两个都返回 True / 文件存在，才继续往下走。

---

## 3. 15 分钟跑通第一个程序

### 3.1 建一个练习目录

**不要**在 SDK 目录或 Valley 源码树里写练习代码，单独建一个目录：

```powershell
New-Item -ItemType Directory -Force D:\valley-lab\hello | Out-Null
Set-Location D:\valley-lab\hello
```

### 3.2 两个文件

`CMakeLists.txt`：

```cmake
cmake_minimum_required(VERSION 3.20)
project(hello_valley LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ipc CONFIG REQUIRED)

add_executable(hello_channel hello_channel.cpp)
target_link_libraries(hello_channel PRIVATE valley::ipc)

if (MSVC)
  target_compile_options(hello_channel PRIVATE /W4 /utf-8)
endif()
```

`hello_channel.cpp`：

```cpp
#include "ipc/channel.h"

#include <cstdint>
#include <cstdio>

int main()
{
    ipc::Channel channel{ipc::Channel::Config{8, 1}};

    auto subscriber = channel.subscribe();
    auto reader = subscriber->make_reader();

    if (!channel.publish(std::uint64_t{42}))
        return 1;

    if (reader->try_read() && reader->value() == 42)
        std::puts("received 42");
    reader->unpin();

    return 0;
}
```

### 3.3 构建并运行（Windows）

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'

cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK"
cmake --build build --config Release

# 运行前把 SDK 的 bin 加进 PATH，否则找不到 ipc.dll
$env:PATH = "$SDK\bin;$env:PATH"
.\build\Release\hello_channel.exe
```

看到这一行就成功了：

```text
received 42
```

> 如果 `cmake --build` 产出的目录是 `build\` 而不是 `build\Release\`，说明用的是单配置
> 生成器（Ninja），可执行文件在 `.\build\hello_channel.exe`。

### 3.4 三个最常见的失败点

| 现象 | 原因 | 处理 |
|---|---|---|
| CMake 报 `Could not find a package configuration file provided by "ipc"` | `CMAKE_PREFIX_PATH` 指错了层级 | 要指到 SDK 根目录，不是 `lib/cmake/ipc` |
| 运行时弹窗缺 `ipc.dll` / 报 `0xc0000135` | 动态库不在 PATH | 按上面设置 `PATH`，或把 dll 拷到 exe 同目录 |
| 编译报 `C4819` 或一堆莫名其妙的语法错误 | 源码不是 UTF-8 或没加 `/utf-8` | 存成 UTF-8（无 BOM），并保留 `/utf-8` |

---

## 4. 学习地图

按顺序读，每课都自带可运行代码和自检清单：

| 课 | 文件 | 你会得到什么 | 预计 |
|---|---|---|---|
| 0 | [00_introduction.md](00_introduction.md) | 说清 Valley 是什么：六张图 + 生命周期 + 能力边界 | 20 分钟 |
| 1 | [01_channel.md](01_channel.md) | 会用 Channel 收发消息和任意结构体，理解游标/pin/丢弃 | 40 分钟 |
| 2 | [02_event_and_synchronized.md](02_event_and_synchronized.md) | Event/Notification（含跨进程 notification 段）、Synchronized 共享状态 | 50 分钟 |
| 3 | [03_multi_process.md](03_multi_process.md) | 看懂 topology.json，起 supervisor + monitor，理解 attach 九步时序，写 publisher/subscriber | 70 分钟 |
| 4 | [04_recording.md](04_recording.md) | 理解 Recorder / bundle / Trigger，能跑出并打开 MCAP | 30 分钟 |
| 5 | [05_workset_and_shared.md](05_workset_and_shared.md) | 用 Workset_executor / Task 编排任务；用 shared 区域的 Synchronized / Seqlock 共享状态 | 60 分钟 |
| 6 | [06_serve.md](06_serve.md) | 用 Event_loop + Server/Client 写 RPC；方法号与能力协商、跨机 TCP、保活与安全边界 | 70 分钟 |
| — | [99_faq.md](99_faq.md) | 排错速查与下一步阅读路线 | 随时查 |

**附录（独立成文，不属于课程顺序）**

| 文件 | 内容 |
|---|---|
| [07_compare_cyber_rt.md](07_compare_cyber_rt.md) | Valley 与 Apollo Cyber RT 的逐项对比、概念迁移对照、选型清单 |

时间紧的话，最小路径是 **第 0 课 + 第 1 课 + 第 3 课的 3.1～3.4 节**：先知道整体是什么，
再能发一条数据，最后看见它在拓扑里流动。

> 第 5 课的两个片段有可编译版本：[examples/](examples/README.md)（`workset_demo`、
> `shared_pool_demo`、`cyclic_task_demo`），只依赖已安装的 SDK。

---

## 5. 术语表

| 术语 | 含义 | 一句话记忆 |
|---|---|---|
| `application` | 一套拓扑的名字，决定控制端点地址 | 名字不一致就连不上 |
| topology | `topology.json` 描述的 group / topic / shared / notification | supervisor 的施工图 |
| group | topic 的逻辑分组，如 `/sensor` | 只是命名空间，不影响传输 |
| topic | 一条 Channel 的名字，如 `/sensor/imu` | 数据的最小单位 |
| `ring_size` | Channel 环形缓冲的槽位数 | 能缓存多少条未读 |
| `data_size` / `payload_size` | 每个槽位附带的 payload 字节数 | 一条消息最大多少字节 |
| publisher slot | 唯一的写者身份 | 同一 topic 同时只能有一个 |
| subscriber slot | 一个订阅者的读位置和游标 | 拓扑里写了几个就是几个 |
| pin / unpin | 读者占住某条消息不被覆盖 | 处理完必须放手 |
| dropped | 因为落后太多被跳过的消息数 | 该加 `ring_size` 或提速了 |
| Event | "某事发生了"的句柄，只能 emit | 只置位，不执行处理函数 |
| Notification | 承载事件的等待对象 | `wait()` 等，`poll()` 取 |
| Synchronized\<T\> | 跨进程的带锁 T | 要读改写就用它 |
| Recorder / bundle / Trigger | 录制器 / 录制分组 / 时间窗触发 | 一个 bundle 一份 MCAP |
| MCAP | 录制文件格式，Foxglove 可直接打开 | 事后复盘用 |

---

## 6. 三条铁律

```text
1. 只用 include/ 下的公开头。
   不要 include "src/..."、"detail/..."、"internal/..."——它们随时会改布局。

2. C++17 封顶。
   不能用 std::span / std::format / concept / 协程，也不要开 /std:c++20。

3. application 名必须全链路一致。
   supervisor、每个客户端进程（exec::initialize）、monitor 用同一个名字，否则端点对不上。
```

---

## 7. 学完之后

- 想改配置/部署：读 [../runbook.md](../runbook.md)
- 想理解为什么这样设计：读 [../architecture.md](../architecture.md)、[../core_paths.md](../core_paths.md)
- 想查公开 API 清单：[api_surface.md](../../../valley-sdk/docs/api_surface.md)（SDK 仓库）
- 想读源码（可选，不属于 SDK 使用面）：从 `valley/ipc/src/channel_impl.h` 的 `read_next()` / `publish()` 开始，那是整个数据面的心脏

> 本指南只做入门，不替代设计文档。设计与实现不一致时，以 `docs/` 下的设计文档和代码为准；
> 发现指南里的命令/API 过期，请直接改这份文件。
>
> 归属说明：正式的**用户文档**属于独立的 `valley-sdk` 仓库（`docs/getting_started.md`、
> `docs/api_surface.md`）。本目录是面向初学者的课程化版本，内容稳定后可以整体拷到
> `valley-sdk/docs/beginner/`，避免两份文档各自漂移。
