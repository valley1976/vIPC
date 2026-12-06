# 第 5 课：Workset 与 shared —— 任务集和共享状态

> 目标：搞清两种"多进程协作"的写法：用 Workset 编排"谁来执行哪个任务"，
> 用 shared + `Synchronized<T>` 共享"一份大家都要读写的状态"。
> 前置：[03_multi_process.md](03_multi_process.md)（拓扑与 `exec::initialize`）。
> 本课的可编译版本在 [examples/](examples/README.md)：`workset_demo` 与 `shared_pool_demo`。

---

## 1. 本章解决什么问题

前面的课解决了两件事：数据怎么流（Channel）、事件怎么通知（Event/Notification）。
但还有两类需求它们都不太合适：

```text
1. "任务"：A 进程负责执行 plan/act，B 进程决定什么时候执行某一个。
2. "状态"：多个进程都要读改写同一份参数，而且要求加锁、崩溃可恢复。
```

Valley 的答案：

| 需求 | 用什么 | 关键点 |
|---|---|---|
| 跨进程编排任务 | `ipc::Workset` + `exec::Workset_executor` + `exec::Task` | 调度只置位，执行方 `poll()` 才跑 |
| 跨进程共享状态 | `ipc::Synchronized<T>`（拓扑 `shared` 区域 / `Synchronized_pool`） | 带 robust mutex，崩溃可修复 |

---

## 2. Workset 是什么

`ipc::Workset` 是放在**调用方提供的一块内存**里的"任务集 + 状态机"：

```text
+------------------------------------------------------+
| Workset（共享内存里的一块区域）                       |
|  task 0  [ ]   task 1  [x]   task 2  [ ]             |  ← 每个 task 有 2-bit 状态
|  executor epoch = 7                                  |
|  auto-reset event（内置，用来 poll_wait）             |
+------------------------------------------------------+
        ▲                                  │
        │ schedule(i)：只把状态置为"待执行"   │ poll()：真正执行回调
        │ （任何拿到 Task 的进程都可以）      │ （只有持有 executor 的进程执行）
```

三条规则：

1. **`schedule()` 不执行任何代码**，只做状态迁移；重复调度同一个 task 会返回
   `{accepted=false, already=true}`（已经待执行/执行中）。
2. **执行只发生在 `poll()` / `poll_wait()` 里**，由持有 executor 的线程驱动。
3. **一个 workset 同时只能有一个 executor**（robust mutex 独占），第二个
   `acquire_workset_executor` 拿到的 `locked()` 是 false。

`executor_epoch` 是 supervisor 每次 attach 时推进的序号，用来做 fencing：
换了 executor 之后，旧 epoch 的调度不会被执行。

---

## 3. 拓扑里的 workset 段

```json
{
  "application": "workset-demo",
  "channel": [
    {"group": "/demo", "topic": [{"name": "/demo/imu"}]}
  ],
  "workset": [
    {"name": "control", "tasks": ["plan", "act"]}
  ]
}
```

- `name` 是 workset 名，客户端 `exec::acquire_workset_executor("control")` 用它；
- `tasks` 的顺序就是 task 下标：`plan` = 0、`act` = 1；
- supervisor 会为 workset 建区域和隐式 wake（`workset/<name>/wake`），客户端不用自己建。

---

## 4. 执行方：Workset_executor

```cpp
#include "exec/initializer.h"

#include <chrono>
#include <cstdio>

int main()
{
    exec::Initializer_options options;
    options.mode = exec::Model::BOTH;          // 同进程起 supervisor + 客户端，方便跑 demo
    options.config_path = "topology.json";     // 必须包含上面的 workset 段
    options.client_name = "workset-demo";

    if (!exec::initialize(options)) {
        std::fprintf(stderr, "initialize failed\n");
        return 1;
    }

    auto executor = exec::acquire_workset_executor("control");
    if (!executor.locked()) {
        std::fprintf(stderr, "another executor holds this workset\n");
        return 1;
    }

    int runs = 0;
    if (!executor.register_task("plan", [&runs] { ++runs; }) ||
        !executor.register_task("act", [&runs] { ++runs; })) {
        std::fprintf(stderr, "register_task failed\n");
        return 1;
    }
    executor.freeze_tasks();                   // 之后不能再注册，热路径不再加锁

    auto task = exec::acquire_task("control", "plan");
    if (!task.valid())
        return 1;

    for (int i = 0; i < 3; ++i) {
        const auto result = task.schedule();   // 只置位，不执行
        if (!result.accepted && !result.already)
            std::fprintf(stderr, "schedule rejected\n");

        executor.poll_wait(std::chrono::milliseconds{100});  // 真正执行
    }

    std::printf("runs=%d\n", runs);            // 3
    return 0;
}
```

要点：

| 调用 | 说明 |
|---|---|
| `acquire_workset_executor(name)` | 拿独占执行权；`locked()` 为 false 表示别人占着 |
| `register_task(index, fn)` / `register_task(name, fn)` | 按下标或按拓扑里的任务名注册；名字来自 supervisor 的任务表 |
| `freeze_tasks()` | 冻结任务表，之后 `poll` 热路径不再加锁；必须在起消费线程前调用 |
| `poll(max_count)` | 非阻塞执行至多 max_count 个已调度任务，返回执行数 |
| `poll_wait(timeout)` | 先 poll，没有任务就等内置 auto-reset event，超时返回 |

> executor 不可拷贝、也不可移动（内部持有 robust mutex），只能就地使用；
> 进程退出时析构会解锁，supervisor 能回收。

---

## 5. 调度方：Task

`exec::Task` 是**只负责调度**的句柄，由 `exec::acquire_task(workset, task)` 创建：

```cpp
auto task = exec::acquire_task("control", "act");
if (!task.valid())
    return 1;

const auto result = task.schedule();
// result.accepted == true  → 这次调度生效
// result.already  == true  → 之前已经待执行/执行中，本次被合并
```

`Task::workset_name()` / `task_name()` 用来回查自己绑到了谁。`Task` 可以跨进程拿，
所以典型分工是：

```text
调度进程：acquire_task(...) -> schedule()      （只发令，不执行）
执行进程：acquire_workset_executor(...) -> 注册回调 -> poll_wait()（只执行，不发令）
```

这也解释了为什么 Workset 不放在 `exec` 的公开面：核心状态机在 `ipc::Workset`，
`exec` 只提供"执行者/调度者"两个角色封装。

---

## 6. shared：跨进程共享状态（rc18）

`topology.json` 的 `shared` 段用于预分配命名区域。rc18 起公开 SDK 提供了两套用法：

| 用法 | 适合 | 入口 |
|---|---|---|
| `ipc::Synchronized<T>` | 读改写都频繁、要求互斥 | `exec::create_shared<T>` / `exec::acquire_shared<T>` |
| `ipc::Seqlock<T>` | 读多写少、读者不想被锁阻塞 | `exec::create_seqlock<T>` / `exec::acquire_seqlock<T>` |

### 6.1 拓扑

```json
"shared": [
  {"name": "param", "size": "1KB"},
  {"name": "pose",  "size": "1KB"}
]
```

- `size` 是区域大小，支持 `"512B"` / `"4KB"` / `"1MB"`；要大于 `Synchronized<T>::required_size()`
  或 `Seqlock<T>::required_size()`；
- 区域名全局唯一，且不能和 topic / workset 重名（supervisor 启动时会校验）；
- supervisor 启动时建好，进程退出才销毁。

### 6.2 Synchronized\<T\>：create 一次，之后 acquire

```cpp
#include "exec/initializer.h"

struct Params
{
    std::uint64_t mode = 0;
    double gain = 1.0;
};
```

```cpp
// 第一个进程：初始化（同一块区域只能成功一次）
auto params = exec::create_shared<Params>("param", Params{});
params.apply([](Params& value) { value.mode = 2; });
```

```cpp
// 其它进程：打开已经初始化的槽位；没初始化过会抛异常
auto params = exec::acquire_shared<Params>("param");
const auto mode = params.apply([](const Params& value) { return value.mode; });
```

三条前置条件：

1. **先 `exec::initialize()`**；
2. **先 attach 至少一个 topic**（publisher / subscriber / workset 任选其一）——
   shared 区域是随 `Attach_response` 下发的，没 attach 过就是空；
3. `create_shared` 只能成功一次，后续进程必须 `acquire_shared`。

> mutex 名称由 SDK 自动生成（`vIPC-shared-<application>-<name>`），不用自己传；
> 这也意味着**改 `application` 名等于换了一套共享区域**。

### 6.3 Seqlock\<T\>：读多写少

`Seqlock` 的读者不加锁：读两次 sequence，一致就用快照，不一致就重试；写者由
`Seqlock_writer` 独占（robust mutex），同一时刻只有一个写者。

```cpp
#include "exec/initializer.h"

struct Pose
{
    double x = 0.0;
    double y = 0.0;
};
```

```cpp
// 写者进程：创建（或接管）并写
auto writer = exec::create_seqlock<Pose>("pose", Pose{});
writer->apply_write([](Pose& pose) { pose.x += 1.0; });
```

```cpp
// 读者进程：只读，不阻塞写者
auto pose = exec::acquire_seqlock<Pose>("pose");

pose.apply_read([](const Pose& value) {
    // 这里拿到的是稳定快照
});

// 或者自己处理重试失败（16 次拿不到就返回 false）
const bool ok = pose.try_apply_read([](const Pose& value) { use(value); });
```

要点：

| 项 | 说明 |
|---|---|
| 单写者 | 跨进程由 robust mutex 保证；`create_seqlock` / `acquire_seqlock_writer` 抢不到会失败 |
| 进程内缓存 | 同一个进程重复调用返回同一个 writer（Broker 缓存），不会重复占槽 |
| `apply_read` | 重试 1024 次仍失败会抛异常（说明写者卡住了） |
| `try_apply_read` | 最多重试 `max_attempts`（默认 16），失败返回 false，不抛 |
| T 约束 | trivially copyable / trivially destructible / default constructible，`alignof(T) <= 64` |

读多写少（位姿、状态、配置快照）优先 Seqlock；需要"读-改-写"的一致性，
用 6.2 的 `Synchronized<T>`。

### 6.4 不接 supervisor 的本地验证

想先理解池的布局和语义，可以在一段自管内存上直接建 `Synchronized_pool`，
不依赖 supervisor（示例见 [examples/shared_pool_demo.cpp](examples/shared_pool_demo.cpp)）：

```cpp
#include "ipc/synchronized_pool.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

struct Counter
{
    std::uint64_t value = 0;
};

int main()
{
    alignas(64) static std::byte storage[2048]{};

    const std::vector<ipc::Synchronized_spec> specs{
        ipc::make_synchronized_spec<Counter>("state")};

    if (ipc::Synchronized_pool::required_size(specs) > sizeof storage)
        return 1;

    auto pool = ipc::Synchronized_pool::create(
        ipc::Region_view{storage, sizeof storage, "demo-pool"}, specs);
    if (!pool.valid())
        return 1;

    auto state = pool.create<Counter>("state", {});
    state.apply([](Counter& counter) { counter.value = 42; });

    auto reopened = ipc::Synchronized_pool::open(
        ipc::Region_view{storage, sizeof storage, "demo-pool"});
    const auto value = reopened.open<Counter>("state").apply(
        [](const Counter& counter) { return counter.value; });

    std::printf("value=%llu\n", static_cast<unsigned long long>(value));
    return value == 42 ? 0 : 1;
}
```

> 这块内存换成 supervisor 的 shared 区域时，用 `exec::acquire_raw_shared(name)` 取
> `Shared_region_view{data, size, name}`，再交给 `Synchronized_pool::open`。
> 这是高级入口，不提供锁保护，日常直接用 6.2 / 6.3 的模板入口。

---

## 7. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| `locked()` 是 false | 另一个进程/线程已经持有 executor | 确认没有重复 acquire；旧进程退出后再试 |
| `schedule()` 返回 `accepted=false, already=false` | task 下标/名字不存在，或 workset 未 attach | 检查拓扑 `tasks` 与 `acquire_task` 的名字 |
| 注册了任务但 `poll` 不执行 | 没 `schedule`，或 `freeze_tasks` 前注册失败 | 先 `schedule` 再 `poll`；检查 `register_task` 返回值 |
| `poll_wait` 一直超时 | 没有调度方，或 wake 名字不匹配 | 确认调度方在同一 application、同一 workset |
| `create_shared<T>` 抛 `region is already initialized` | 区域已经 create 过 | 后续进程改用 `acquire_shared<T>` |
| `acquire_shared<T>` 抛 `not ready` | 还没人 `create_shared`，或 application 名不一致 | 先由 owner 进程 create；核对 application |
| `acquire_raw_shared` 返回无效 | 还没 attach 任何 topic，或拓扑没有该 `shared` 项 | 先 acquire 一个 topic；`--check-config` 看 shared 数量 |
| `create_seqlock` / `acquire_seqlock_writer` 抛 busy 或返回空 | 已有写者持有 robust mutex | 确认旧写者退出；一个 seqlock 只能有一个 writer |
| `Seqlock<T>` 编译失败 | T 不是 trivially copyable / default constructible，或 `alignof(T) > 64` | 换成小 POD |
| `Synchronized<T>` 编译失败 | T 不是 trivially copyable / standard layout | 换成 POD，或改用 Channel 传 |

---

## 8. 自检

- [ ] Workset 的 `schedule()` 和 `poll()` 各做什么？为什么拆开？
- [ ] 一个 workset 能有几个 executor？第二个会怎样？
- [ ] `freeze_tasks()` 为什么必须在起消费线程前调用？
- [ ] `Task` 和 `Workset_executor` 为什么通常在不同进程？
- [ ] `create_shared<T>` 和 `acquire_shared<T>` 的分工是什么？为什么不能都 create？
- [ ] `Seqlock<T>` 为什么允许读者不加锁？它要求 T 满足什么？
- [ ] 什么场景用 `Synchronized<T>`，什么场景用 `Seqlock<T>`？

动手：把本课代码跑起来——[examples/](examples/README.md) 里有
`workset_demo`（BOTH 模式，自带 supervisor）、`shared_pool_demo`（本地池）
和 `shared_region_demo`（rc18 的 create_shared / seqlock）。

进阶阅读：`valley/exec/docs/exec_design.md`、`valley/ipc/docs/channel_design.md`
（Workset 状态机与 Channel 的关系），以及 `valley/ipc/tests/synchronized_pool_test.cpp`。

上一课：[04_recording.md](04_recording.md) ｜ 下一课：[06_serve.md](06_serve.md)
