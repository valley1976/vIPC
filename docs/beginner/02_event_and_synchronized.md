# 第 2 课：Event / Notification 与 Synchronized

> 目标：分清"数据"和"事件"；会用 Event + Notification 做不空转的通知；会用 Synchronized\<T\>
> 共享一份带锁状态。
> 前置：[01_channel.md](01_channel.md)。

---

## 1. 本章解决什么问题

Channel 解决"数据怎么过去"。但系统里还有另一类消息：

```text
相机被遮挡了
安全带没系
标定参数该重新加载了
录制该开始了
```

这些不是数据流，是**状态变化**。如果订阅者靠轮询 Channel 或标志位来判断，会有两个问题：

- 轮询太慢 → 响应延迟不可控；
- 轮询太快 → 空转烧 CPU，实时系统里这是致命的。

Valley 把它拆成两个角色：

| 角色 | 职责 | 谁调用 |
|---|---|---|
| `ipc::Event` | 往某个事件组的某一位"置位 + 唤醒" | 发现问题的一方 |
| `ipc::Notification` | 承载事件位图，提供 `wait()` / `poll()` | 处理问题的一方 |

**最重要的一条设计约束：`Event::emit()` 不执行任何处理函数。**
它只做两件事：把共享内存里的位图置位、唤醒正在 `wait()` 的进程。真正的处理逻辑在等待方。
这样 emitter 永远不会被慢消费者拖住——在实时系统里这是硬要求。

---

## 2. 数据流

```text
     emitter process                          waiter process
  +--------------------+                  +----------------------+
  | Event              |   emit()         | Notification         |
  | {"FAULT","camera"} | ---------------> | bitmap: bit0 = 1     |
  +--------------------+  set + signal    | wait() wakes up      |
                                          | poll() -> 0 (consume)|
                                          +----------------------+
```

两个机制各管一半，职责不能混：

- **共享内存位图**负责"不丢"：没人 poll 时位一直留着；
- **内核 auto-reset event** 负责"不空转"：`wait()` 睡着，有人 set 才醒。

所以：重复 `set` 同一位不会产生第二个 token；`wait()` 醒来也不代表事件被消费，
必须再 `poll()` 把它取走。

---

## 3. 逐行读懂 minimal_event

```cpp
alignas(64) std::byte storage[256]{};

auto notification = ipc::Notification::create(
    storage, sizeof storage, "FAULT", {"camera"});
if (!notification.valid())
    return 1;
if (!ipc::Event::bind("FAULT", notification))
    return 2;

ipc::Event event{"FAULT", "camera"};
if (!event.valid())
    return 3;

event.emit();

const bool received =
    notification.wait(std::chrono::milliseconds{100});
if (received && notification.poll() == 0)
    std::puts("received camera event");

ipc::Event::unbind("FAULT");
return received ? 0 : 4;
```

逐行拆：

| 代码 | 含义 |
|---|---|
| `alignas(64) std::byte storage[256]` | 事件状态放在一块原始内存里；对齐和大小由 `required_alignment()` / `required_size()` 决定，64 和 256 是这个版本的够用值 |
| `Notification::create(mem, size, "FAULT", {"camera"})` | 组名 `FAULT`，组内事件表只有一项 `camera`；返回的句柄是**非拥有**的，析构不释放内存 |
| `Event::bind("FAULT", notification)` | 把组名和这块内存绑定，并**冻结**事件名表（之后不能再 `set_event_names`） |
| `Event{"FAULT", "camera"}` | 拿到"组 + 事件名"的句柄；名字不在表里时 `valid()` 返回 false，`emit()` 静默无效 |
| `event.emit()` | 置位 `camera` 那一位，并唤醒等待者；**不执行任何业务代码** |
| `notification.wait(100ms)` | 阻塞直到"至少有一位被置位"，超时返回 false；**不消费** |
| `notification.poll()` | 非阻塞取走一个事件，返回下标；没有则返回 -1 |
| `Event::unbind("FAULT")` | 解绑，进程退出前清理全局映射 |

跨进程时，`storage` 换成 supervisor 创建的那块区域即可，代码结构不变。

---

## 4. 语义速查

| 调用 | 阻塞 | 消费事件 | 返回 |
|---|---|---|---|
| `emit()` | 否 | 否 | void（无效句柄静默忽略） |
| `set(i)` | 否 | 否 | bool（置位第 i 位） |
| `wait()` / `wait(timeout)` | 是（可超时） | **否** | bool（超时/无效为 false） |
| `poll()` | 否 | **是** | int（事件下标，无事件为 -1） |
| `reset()` | 否 | 清空所有位 | void |
| `empty()` | 否 | 否 | bool（当前没有待处理位） |

常见用法是"先 wait 后 poll"：

```cpp
while (notification.wait(std::chrono::milliseconds{100}))
    while (int idx = notification.poll(); idx >= 0)
        handle(idx);
```

内层 `while` 很重要：一次唤醒可能对应多个已置位的 bit，`poll` 一次只取一个。

> 一个进程里组名是全局的（`Event::bind` 按组名查表）。同一个组里不要在两处
> `bind` 不同的 Notification，否则后者会覆盖前者。

---

## 5. 动手：两个事件

```cpp
#include "ipc/event.h"
#include "ipc/notification.h"

#include <chrono>
#include <cstddef>
#include <cstdio>

int main()
{
    alignas(64) std::byte storage[256]{};

    auto notification = ipc::Notification::create(
        storage, sizeof storage, "ALARM", {"camera_blocked", "seat_belt"});
    if (!notification.valid())
        return 1;
    if (!ipc::Event::bind("ALARM", notification))
        return 2;

    ipc::Event camera{"ALARM", "camera_blocked"};
    ipc::Event belt{"ALARM", "seat_belt"};

    camera.emit();
    belt.emit();

    if (notification.wait(std::chrono::milliseconds{100})) {
        while (int idx = notification.poll(); idx >= 0)
            std::printf("event %d: %s\n", idx,
                        notification.event_name(static_cast<std::size_t>(idx)).c_str());
    }

    ipc::Event::unbind("ALARM");
    return 0;
}
```

预期输出（一次 wait 之后，连续 poll 出两个事件）：

```text
event 0: camera_blocked
event 1: seat_belt
```

> 用 `notification.event_name(i)` 反查名字，比在业务里硬编码下标更稳；
> 用 `notification.index_of("seat_belt")` 可以反查下标。

---

## 6. 跨进程：拓扑里的 notification 段

前面的 `Notification::create` 只在**一个进程**里有效。跨进程时由 supervisor 按拓扑建好，
客户端通过 `exec::acquire_notification` / `exec::acquire_event` 附着：

```json
"notification": [
  {"name": "FAULT", "event": ["安全带未系", "相机被遮挡"]}
]
```

`event` 的顺序就是位下标（`安全带未系` = 0）。客户端只需要名字，不需要 region
（下面两段都是片段，运行前要先 `exec::initialize({BROKER, application, client_name})`）：

```cpp
#include "exec/initializer.h"

#include <chrono>
#include <cstdio>

// 等待方：阻塞等，再逐个消费
auto notification = exec::acquire_notification("FAULT");
if (!notification)
    return 1;

while (notification->wait(std::chrono::milliseconds{100})) {
    while (int idx = notification->poll(); idx >= 0)
        std::printf("fault bit %d\n", idx);
}
```

```cpp
// 触发方：只置位 + 唤醒，不执行业务
auto event = exec::acquire_event("FAULT", "相机被遮挡");
if (event)
    event->emit();
```

和本地版本的对应关系：

| 本地 | 跨进程 | 谁建 |
|---|---|---|
| `Notification::create(mem, size, "FAULT", events)` | 拓扑 `notification` 段 | supervisor |
| `Event::bind("FAULT", notification)` | 不需要，`acquire_event` 内部完成 | — |
| `Event{"FAULT", "camera"}` | `exec::acquire_event("FAULT", "camera")` | 客户端 |

三条跨进程语义：

1. **不重放**：supervisor 重启、客户端重连后，之前 emit 过的事件不会补发；
2. **不丢位**：没人 poll 时位图一直留着（这是位图的职责，不是内核 event 的）；
3. **recorder 的唤醒也是 notification**：拓扑里写了 `recorder` 段时，supervisor 会为每个
   bundle 生成 `<recorder>-<bundle>`（内容是该 bundle 的 topic 加一个 `$local_wake`），
   录制端用 `Recorder::attach_wakeup(bundle, notification, local_wake_index)` 附着。

---

## 7. Synchronized\<T\>：共享一份带锁状态

事件只告诉你"变了"，但没说变成什么。有些状态需要**多方都能读改写**，例如：

```text
当前标定参数、控制模式、急停标志、累计统计
```

用 Channel 广播当然是可行的，但"读一下当前值再改一下"会涉及竞态。`ipc::Synchronized<T>`
把 `Robust_mutex + T` 放进共享内存，给你一个跨进程的加锁对象。

> 本节用 `create_at` 在一块本地内存上演示语义。**跨进程不要自己 `create_at`**：
> rc18 用 `exec::create_shared<T>` / `exec::acquire_shared<T>` 在 supervisor 的
> `shared` 区域上初始化/打开，见第 5 课 6.2；读多写少还可以用 `ipc::Seqlock<T>`（6.3）。

### 逐行读

```cpp
struct Counter
{
    std::uint64_t value = 0;
};

using Sync = ipc::Synchronized<Counter>;

alignas(Sync::required_alignment())
    std::byte storage[Sync::required_size()]{};

Sync sync = Sync::create_at(storage, sizeof storage,
                            Sync::Options{"minimal_sync", {}},
                            Counter{});

sync.apply([](Counter& counter) { counter.value = 42; });
const auto value = sync.apply([](const Counter& counter) { return counter.value; });
```

| 代码 | 含义 |
|---|---|
| `required_alignment()` / `required_size()` | 这块区域需要多少空间、怎么对齐。**不能靠 sizeof(T)**，要加锁和头的开销 |
| `create_at(mem, size, Options{mutex_name, repair}, args...)` | 在原地构造 T 和 robust mutex；`mutex_name` 必须全局唯一 |
| `apply(fn)` | 加锁 → 调用 fn → 解锁；fn 返回什么就返回什么 |
| `apply(fn) const` | 只读版本，fn 收到 `const T&` |
| `try_apply(fn)` | 拿不到锁就立刻返回 false，不阻塞（实时线程里很有用） |
| `get()` | 返回一个 RAII 的锁句柄，支持 `*` / `->`，析构自动解锁 |
| 第二个进程 | 用 `open_at(mem, size)` 附着，**不重新构造** |

### 三条硬约束

```text
T 必须 trivially copyable     —— 不能有 std::string/vector/虚函数
T 必须 standard layout        —— 不能有不同访问级别的成员混排
T 必须 trivially destructible —— 共享内存里的对象不会有人帮你析构
```

违反任意一条，编译期 `static_assert` 就会拦下来。这是好事：它逼着你别把进程本地的东西
塞进共享内存。

### 进程崩溃了怎么办

如果持锁进程被 kill，`Robust_mutex` 会返回"锁原来的主人死了"（`RECOVERED`）。
`Options::repair` 就是给这种情况准备的回调：

```cpp
Sync::Options{
    "calib",
    [](Counter& counter) { counter.value = 0; }  // 把不确定的状态修复成安全值
};
```

不提供 `repair` 时，第一次拿到这种锁会抛 `std::runtime_error`——因为库没法替业务
猜"这份数据还能不能用"。实时系统里建议总是提供，并且修成保守值。

---

## 8. 三件工具怎么选

| 你想干的事 | 用 | 理由 |
|---|---|---|
| 传大块连续数据（图像、点云、IMU 流） | `ipc::Channel` | 零拷贝、有背压指标 |
| 通知"发生了某事" | `Event` + `Notification` | 不空转、不丢位、emit 不阻塞 |
| 共享一个小状态并读改写 | `Synchronized<T>` | 有锁、崩溃可恢复 |
| 共享状态但读远多于写 | `ipc::Seqlock<T>` | 读者无锁、快照读（第 5 课 6.3） |
| 跨进程编排"谁来执行哪个任务" | `ipc::Workset` + `exec::Task` | 调度和执行分离（第 5 课） |

共享内存本身（`shm`）是 Valley 的内部实现，不对外安装。**不要绕过上面几样自己去操作裸共享内存**——
生命周期、对齐、崩溃恢复到那时都得你自己做。

---

## 9. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| `Event::valid()` 是 false | 组名/事件名拼错，或绑定顺序反了 | 先 `create` 再 `bind`，名字逐字对齐 |
| `wait()` 一直超时 | emitter 在别的进程但组名不同，或根本没 `bind` | 检查组名；跨进程不要各自 `create`，要依附 supervisor 的区域 |
| `emit()` 了但 `wait()` 醒两次 | 正常现象：位图 + 内核事件是两套机制 | 用 `while (poll() >= 0)` 把位取干净 |
| `poll()` 返回 -1 但仍觉得有事件 | `wait()` 已把内核事件 auto-reset 了，位图也空 | 说明真的处理完了 |
| `Synchronized` 编译失败 | T 里有 `std::string` / 非平凡析构 | 换成 POD，或用 Channel 传 |
| `create_at` 抛 `region is already initialized` | 对同一块区域 create 了两次 | 第二个进程必须用 `open_at` |
| 进程崩溃后 `apply` 抛异常 | 没提供 `repair` 回调 | 加 `Options::repair`，修成安全值 |

---

## 10. 自检

- [ ] `emit()` 会不会执行你自己的处理函数？为什么这样设计？
- [ ] `wait()` 和 `poll()` 各自负责什么？为什么两个都要？
- [ ] 同一事件连续 emit 两次，等待方会收到两个 token 吗？
- [ ] 跨进程时，`Notification` 和 `Event` 是谁建的？客户端怎么拿？
- [ ] `Synchronized<T>` 对 T 有哪三条约束？为什么？
- [ ] 什么时候用 Channel、什么时候用 Synchronized、什么时候用 Workset？

下一课：[03_multi_process.md](03_multi_process.md)
