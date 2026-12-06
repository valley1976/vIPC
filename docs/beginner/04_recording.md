# 第 4 课：录制、Trigger 与 MCAP

> 目标：理解"录制"在 Valley 里的三层结构（Recorder / bundle / Trigger），能跑出 MCAP 文件并用
> Foxglove 打开，知道录制丢数据时先看哪几个指标。
> 前置：[03_multi_process.md](03_multi_process.md)。

---

## 1. 本章解决什么问题

实时系统出问题时，最常见的三句话是：

```text
"刚才那一下丢帧了，但我没看见"
"这个 bug 只在路测出现过一次，复现不了"
"算法改了，怎么证明比上一版好？"
```

日志只能回答"程序说了什么"，回答不了"当时传感器数据长什么样"。录制要解决的是
**把一段时间窗口内的原始数据完整保存下来，事后能按时间回放**。

Valley 的做法：

```text
Channel（共享内存里的实时数据）
   │  订阅（pull 模式，不占业务线程）
   ▼
Recorder
   ├── bundle "camera" → valley-drive_camera_<UTC>_0.mcap
   └── bundle "sensor" → valley-drive_sensor_<UTC>_0.mcap
          ▲
          │ 什么时候开始录、录多久
       Trigger（时间窗 + topic 列表）
          └── 完成时生成 manifest.json（记录这份数据是什么、覆盖哪些 topic）
```

三个词一定要分清：

| 术语 | 是什么 | 类比 |
|---|---|---|
| Recorder | 一个录制器对象，管理多个 bundle | 录音机 |
| bundle | 一组 topic + 独立文件 + 写入策略 | 一条音轨 |
| Trigger | "录 [t-before, t+after] 这段，只要这些 topic" | 按下录制键 |
| MCAP | 落盘的文件格式（容器 + schema + 消息） | 磁带 |
| manifest | 一次 Trigger 的说明文件（JSON） | 磁带盒上的标签 |

---

## 2. 关键设计：Recorder 是"拉"的

rc15 起 Broker 已经没有托管读取线程，所有订阅都是 pull 语义：你拿一个
`exec::Subscriber`，由使用方按自己的节奏读。

录制更不能用回调：磁盘慢的时候回调会被拖住，进而拖慢整个进程。所以 Recorder 走
**pull 模式**，并且它自己持有拉取线程：

```cpp
auto subscriber = exec::acquire_subscriber("/sensor/imu", "recorder");
ipc::Channel& channel = subscriber->channel();   // 交给 Recorder 用
```

`data::Recorder` 的 `add_topic` 有两种入口：

| 入口 | 需要什么 | 谁负责订阅 |
|---|---|---|
| `data::Topic` | 一个 `ipc::Channel*` | **Recorder 自己** `subscribe()` 一个槽位 |
| `data::Subscriber_topic` | 一个已 attach 的 `ipc::Channel::Subscriber` | 调用方，Recorder 接管 |

对初学者，用 `data::Topic` 最直接；代价是它会在你已有的订阅之外**再占一个订阅槽位**
（见第 4 节的拓扑注意事项）。

---

## 3. 配置在说什么

`data::Recorder_config` 的结构（字段见 `data/recorder_config.h`）：

```cpp
data::Recorder_config config;
config.name = "valley-drive";

data::Bundle_config camera_bundle;
camera_bundle.name = "camera";
camera_bundle.topics = {
    "/sensor/camera_front", "/sensor/camera_near",
    "/sensor/camera_left",  "/sensor/camera_right",
};
camera_bundle.max_file_size   = 50 * 1024 * 1024;   // 单文件 50MB，满了切分
camera_bundle.write_mode      = data::Write_mode::ASYNC;
camera_bundle.max_queue_bytes = 256 * 1024 * 1024;  // 内存里最多攒 256MB

data::Bundle_config sensor_bundle;
sensor_bundle.name    = "sensor";
sensor_bundle.topics  = {"/sensor/imu", "/sensor/lidar"};
sensor_bundle.max_file_size = 50 * 1024 * 1024;
sensor_bundle.write_mode    = data::Write_mode::ASYNC;

config.bundles = {camera_bundle, sensor_bundle};
```

几个必须知道的约束：

| 约束 | 原因 |
|---|---|
| 同一 topic **不能**出现在两个 bundle 里 | 否则同一条消息会被写两遍，文件也对不上 |
| `ASYNC` 关掉后是同步写 | 同步写会阻塞拉取线程，只在调试时用 |
| `max_queue_bytes` 是内存上限 | 磁盘跟不上时会丢；丢的数据计入 `dropped` |
| 每个 bundle 有自己的 schema 表 | 同一个 bundle 里的 topic 用同一套编码更省事 |

---

## 4. 录制端的最小骨架

先跑单进程版本：自己建一条 Channel，把它的地址交给 Recorder。跨进程时只是把
“自建 Channel”换成 `exec::acquire_subscriber(...)->channel()`（见本节末尾的注意）。

```cpp
#include "data/recorder.h"
#include "ipc/channel.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <thread>
#include <utility>

int main()
{
    // 1) 一条 Channel：payload 模式，每帧 64 字节
    ipc::Channel::Config channel_config;
    channel_config.ring_size = 256;
    channel_config.subscriber_size = 4;
    channel_config.payload_size = 64;
    ipc::Channel channel{channel_config};

    // 2) 录制配置：一个 bundle 一份 MCAP
    data::Recorder_config config;
    config.name = "recorder-demo";

    data::Bundle_config bundle;
    bundle.name = "sensor";
    bundle.topics = {"/demo/imu"};
    bundle.max_file_size = 50 * 1024 * 1024;
    bundle.write_mode = data::Write_mode::ASYNC;
    config.bundles = {bundle};

    data::Recorder_options options;
    options.storage_directory = "out";
    options.poll_interval = std::chrono::milliseconds{20};

    auto recorder = data::Recorder::create(config, options);
    if (!recorder) {
        std::fprintf(stderr, "recorder create failed\n");
        return 1;
    }

    // 3) 把 Channel 交给 Recorder；schema 留空表示按 channel 自动选择编码
    data::Topic topic;
    topic.name = "/demo/imu";
    topic.channel = &channel;
    if (!recorder.add_topic(topic)) {
        std::fprintf(stderr, "add_topic failed\n");
        return 1;
    }

    const auto now_ns = [] {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count());
    };

    // 4) 先发几帧“历史数据”，让 Trigger 的前置窗口有内容可录
    for (int i = 0; i < 5; ++i) {
        auto chunk = channel.acquire_chunk();
        if (!chunk)
            return 1;
        const std::uint8_t payload[8] = {static_cast<std::uint8_t>(i)};
        std::memcpy(chunk->data(), payload, sizeof payload);
        chunk->set_size(sizeof payload);
        chunk->set_publish_time_ns(
            now_ns() - 400000000ULL + static_cast<std::uint64_t>(i) * 100000000ULL);
        if (!channel.publish(std::move(*chunk)))
            return 1;
    }

    // 5) 触发窗口：以当前时刻为中心，前后各 1 秒
    auto trigger = data::Trigger::make_unique(
        "manual-1", "recorder-demo",
        std::chrono::milliseconds{now_ns() / 1000000ULL},
        1, 1);
    trigger->topic = {"/demo/imu"};
    if (!recorder.record(std::move(trigger)))
        std::fprintf(stderr, "trigger rejected\n");

    recorder.start();
    std::this_thread::sleep_for(std::chrono::seconds{2});
    recorder.stop();
    return 0;
}
```

要点：

- **顺序是 `add_topic` → `record` → `start`**。`record()` 只登记窗口，`start()` 才起拉取线程；
  窗口里的历史帧来自 Channel 的 ring，所以先发数据再触发才有 pre-roll。
- `data::Topic` 只需要 `name` + `channel`。`schema_name` / `schema_encoding` / `schema_data` /
  `message_encoding` 留空时由 Recorder 按 Channel 类型自动选；要让 Foxglove 正确解析自定义消息，
  就必须自己填（写错不会报错，只会显示 unknown schema）。
- `Trigger::make_unique(name, origin, trigger_time, before_sec, after_sec)`；
  `trigger_time` 是**绝对时间**（epoch 毫秒），不是"从现在起"。传 0 会被当成 1970 年，
  窗口早就过期，录制不会发生。
- `trigger->topic` 里的名字必须和 `add_topic` 的 `name` 一致。
- `stop()` 会等队列刷完，务必在退出前调用。

> **跨进程录制**：Channel 来自 `exec::acquire_subscriber(topic, "recorder")->channel()`。
> 注意 Recorder 用 `data::Topic` 时会**自己再订阅一个槽位**，所以这个 topic 的
> `subscriber_size` 要比订阅者名单多 1；否则 `add_topic` 拿不到槽位，录制静默失败。
> 拓扑里显式写 `"subscriber_size": 3` 这类值即可（见第 3 课拓扑字段表）。

---

## 5. 动手：跑一遍真实录制

把第 4 节的骨架存成 `recorder_demo.cpp`，配一个最小的 CMake 工程：

```cmake
cmake_minimum_required(VERSION 3.20)
project(recorder_demo LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(data CONFIG REQUIRED)
add_executable(recorder_demo recorder_demo.cpp)
target_link_libraries(recorder_demo PRIVATE valley::data)
```

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK"
cmake --build build --config Release

$env:PATH = "$SDK\bin;$env:PATH"
.\build\Release\recorder_demo.exe
```

`stop()` 之后，`out/` 目录里会出现：

```text
out/
  recorder-demo_sensor_<UTC>_0.mcap
  trigger_manual-1_..._manifest.json
```

### 怎么验证录对了

1. **看 manifest**：`trigger_*.json` 里有这次触发的时间窗、topic 列表、生成的文件名。
2. **看指标**：把下面这段加到 `stop()` 后面，就能看到每个 bundle 的
   `written / dropped / segment_count / pre_roll_truncated / late_triggers`：

   ```cpp
   for (const auto& m : recorder.metrics())
       std::printf("bundle=%s written=%llu dropped=%llu segments=%llu\n",
                   m.name.c_str(),
                   static_cast<unsigned long long>(m.written),
                   static_cast<unsigned long long>(m.dropped),
                   static_cast<unsigned long long>(m.segment_count));
   ```

   | 指标 | 含义 | 正常值 |
   |---|---|---|
   | `written` | 实际写入的消息数 | 越大越好，和预期量级对得上 |
   | `dropped` | 因为队列满被丢的 | **应该是 0**；不为 0 就加 `max_queue_bytes` 或换更快的盘 |
   | `segment_count` | 切出了几个文件 | 和 `max_file_size` 对得上 |
   | `pre_roll_truncated` | 触发时间太早，想要的"前 N 秒"数据还没开始录 | 启动后立刻触发会见到，属正常 |
   | `late_triggers` | 触发来得太晚，窗口已经错过 | 应为 0；不为 0 说明阻塞了 |

3. **用 Foxglove 打开**：下载 [Foxglove Studio](https://foxglove.dev/)，拖入 `.mcap`，
   在面板里能看到时间轴、topic 列表和原始图像/点云。schema 写对的话可以直接可视化。

---

## 6. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| `record()` 返回 false | 同一 topic 在两个 bundle 里，或 trigger 时间已过 | 检查 bundles 的 topic 是否有交集 |
| MCAP 打开后全是 "unknown schema" | `schema_name` / `schema_encoding` / `schema_data` 不对 | 用真实 schema；Foxglove 官方消息集可直接取它的 schema 文本 |
| 文件很小、`dropped` 很大 | 磁盘写入跟不上 | 换 SSD、加大 `max_queue_bytes`、减小 payload 或降低频率 |
| 触发后没有文件 | topic 没 `add_topic`，或 trigger 的 `topic` 列表为空 | 两边都要有 |
| `pre_roll_truncated` 非 0 | 触发时刻之前的数据没录到 | 先 `start()` 再等一会儿再触发 |
| 程序退出后文件损坏 | 没调 `stop()` | 用 RAII 保证退出路径一定 `stop()` |

---

## 7. 自检

- [ ] Recorder 为什么用 pull 模式而不是回调？
- [ ] bundle 和 topic 是什么关系？为什么 topic 不能跨 bundle 重复？
- [ ] `dropped` 和 `pre_roll_truncated` 分别代表什么？
- [ ] 别人打不开你的 MCAP，你先检查哪三个字段？
- [ ] Trigger 的 `before` / `after` 是相对什么时刻？

进阶阅读：`valley/data/docs/recorder_design.md`、`trigger_recording_design.md`（设计文档，
解释为什么这样切分 bundle、窗口怎么对齐）。

下一课：[05_workset_and_shared.md](05_workset_and_shared.md)
