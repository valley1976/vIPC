# 第 1 课：Channel —— 数据怎么流动

> 目标：会创建 Channel、发布消息、读消息、传任意结构体，并且理解"游标、pin、丢弃"这三件事。
> 前置：已完成 [README](README.md) 的 15 分钟跑通。

---

## 1. 本章解决什么问题

进程 A 每秒产生 100 帧 2MB 的图像，进程 B 要看图，进程 C 要存图。

如果用 socket：A 要 memcpy 一份、B 收到再 memcpy 一份、还要定义序列化格式；一帧就是好几毫秒的 CPU。

Valley 的做法是把一块**固定大小**的共享内存当作环形传送带：

- 写者往下一个空槽写，写完只推进一个索引（一次原子写）；
- 读者各自记着自己读到哪了，直接读共享内存，**不做任何拷贝**；
- 槽位不够时覆盖最旧的，读者落后太多就丢帧，并且丢帧数可查。

`ipc::Channel` 就是这条传送带。它既可以单进程用（本课），也可以跨进程用（第 3 课），
API 完全一样——这是 Valley 故意设计的：**先在本机把逻辑写对，再挂到拓扑上**。

---

## 2. 心智模型

```text
                      ring_size = 8（槽位数）
        ┌────┬────┬────┬────┬────┬────┬────┬────┐
 slot:  │ 0  │ 1  │ 2  │ 3  │ 4  │ 5  │ 6  │ 7  │
        └────┴────┴────┴────┴────┴────┴────┴────┘
          ▲                        ▲
          │                        │
      write_index=2          subscriber.cursor=1
      （下一个要写的位置）      （下一个要读的位置）

 publish(value)  ──▶  写 slot[2]，然后 write_index 变成 3
 try_read()      ──▶  读 slot[1]，cursor 变成 2，并把 slot[1] pin 住
 unpin()         ──▶  松开 slot[1]，写者可以覆盖它
```

五个必须分清的概念：

| 概念 | 是什么 | 类比 |
|---|---|---|
| slot | 一个槽位，存 `uint64` 值 + 可选 payload | 传送带上的一格 |
| 位置号（position） | 每次 publish 递增的序号，不是槽位下标 | 第几件货物 |
| 写索引（write_index） | 下一次 publish 的位置 | 装货口 |
| 游标（cursor） | 某个订阅者下一次 try_read 的位置 | 取货口 |
| pin | "这条我正在用，别覆盖" | 手上拿着的那件 |

**数据通路上没有队列、没有锁、没有内存分配。** 写者只做原子递增；读者只做原子读和比较。
这就是 Valley 能做到微秒级延迟的原因，也是它要求"固定拓扑、运行期不扩容"的原因。

---

## 3. 逐行读懂第一个程序

```cpp
ipc::Channel channel{ipc::Channel::Config{8, 1}};
```

`Channel::Config` 有三个字段，顺序是：

```cpp
struct Config {
    std::size_t ring_size = 1024;        // 槽位数
    std::size_t subscriber_size = 63;    // 能给几个订阅者分槽位
    std::size_t payload_size = 0;        // 每个槽位附带多少字节（0 = 只传 uint64）
};
```

所以 `{8, 1}` 表示：8 个槽位、只留 1 个订阅者位置、不带 payload。

```cpp
auto subscriber = channel.subscribe();
```

给本进程分配一个订阅槽位，返回 `std::unique_ptr<Subscriber>`。游标从 0 开始，也就是
"从现有最早的一条开始读"。想要"只看最新"用 `subscribe(true)`。

```cpp
auto reader = subscriber->make_reader();
```

拿到读取句柄。一个 Subscriber 可以有多个 Reader（`reader_count()` 可查），它们**共享同一个
游标**，各自记录自己 pin 住的那一条。新手阶段记住一句就够：**一个订阅者一个 Reader 最省心**。

```cpp
if (!channel.publish(std::uint64_t{42}))
    return 1;
```

写一条消息。返回值 `false` 表示这次没写成功（比如没有写者权限、或上一次 chunk 还没提交）。
注意它是 `[[nodiscard]]`，忽略返回值会被警告，这是故意的。

```cpp
if (reader->try_read() && reader->value() == 42)
    std::puts("received 42");
```

- `try_read()`：游标处有消息就读进来并 pin 住，返回 true；没有就返回 false。**不阻塞**。
- `value()`：读到的 `uint64_t`（也可以是序列号、时间戳之类的小元数据）。
- 读到的内容在 `unpin()` 之前保证有效。

```cpp
reader->unpin();
```

松手。**这行千万别忘**——忘记 unpin 会让写者不敢覆盖该槽位，长时间下来就是槽位/内存压力。

---

## 4. 动手 A：连读多条

把 `README` 的 `hello_channel.cpp` 改成：

```cpp
#include "ipc/channel.h"

#include <cstdint>
#include <cstdio>

int main()
{
    ipc::Channel channel{ipc::Channel::Config{8, 1}};

    auto subscriber = channel.subscribe();
    auto reader = subscriber->make_reader();

    for (std::uint64_t i = 1; i <= 5; ++i) {
        if (!channel.publish(i))
            return 1;
    }

    while (reader->try_read()) {
        std::printf("read %llu\n",
                    static_cast<unsigned long long>(reader->value()));
    }

    return 0;
}
```

预期输出：

```text
read 1
read 2
read 3
read 4
read 5
```

三个观察点：

1. 读到的是 **1..5 的顺序**，不是只有最后一条——`try_read()` 是先进先出，不是"取最新"。
2. 循环里没有 `unpin()`。因为**下一次 `try_read()` 会先释放上一条**再读新的（见
   `Reader::try_read()` 里的 `release_current()`）。
3. 读完之后再 `try_read()` 返回 false，因为游标追上了写索引。

### 想看"最新一条"怎么办

```cpp
reader->try_read_latest();      // 跳过中间未读，直接读最新的一条
reader->try_read_nth_latest(2); // 倒数第二条
```

`try_read_latest()` 会把游标直接移到最新一条、**跳过的中间消息不再逐条处理**，适合"监控画面只要最新帧"。
日志/录制这种不能丢的，用 `try_read()` 按序读。

### 一次读一批（减少循环开销）

```cpp
const std::size_t n = reader->try_read_recent(16,
    [](const ipc::Channel::Value&) noexcept {
        // 这里必须 noexcept；不要做耗时操作，更不要在这里 unpin
    });
(void)n;
```

`try_read_recent(max_n, fn)` 最多处理 `max_n` 条，返回处理了几条。注意回调只能拿到
`Value`，拿不到 payload——**带 payload 的消息请用 `try_read()` 单条循环**。

---

## 5. 动手 B：传一个结构体

`uint64` 只能传序号。真实数据要带 payload：

```cpp
#include "ipc/channel.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

struct Imu_sample
{
    std::uint64_t time_ns = 0;
    double accel[3]{};
    double gyro[3]{};
};

int main()
{
    ipc::Channel::Config config;
    config.ring_size = 16;
    config.subscriber_size = 1;
    config.payload_size = sizeof(Imu_sample);

    ipc::Channel channel{config};
    auto subscriber = channel.subscribe();
    auto reader = subscriber->make_reader();

    Imu_sample sample;
    sample.time_ns = 123;
    sample.accel[2] = 9.8;

    // 1) 预留一个槽位
    auto chunk = channel.acquire_chunk();
    if (!chunk || chunk->capacity() < sizeof sample)
        return 1;

    // 2) 直接写进共享内存，少一次拷贝
    std::memcpy(chunk->data(), &sample, sizeof sample);
    chunk->set_size(sizeof sample);

    // 3) 提交
    if (!channel.publish(std::move(*chunk)))
        return 1;

    // 4) 读端
    if (reader->try_read()) {
        const auto* got = static_cast<const Imu_sample*>(reader->payload());
        std::printf("payload_size=%zu accel_z=%.1f\n",
                    reader->payload_size(), got->accel[2]);
    }
    reader->unpin();

    return 0;
}
```

四个要点：

| 步骤 | 为什么要这样 |
|---|---|
| `payload_size = sizeof(Imu_sample)` | 每个槽位预留这么多字节，**创建后不能改** |
| `acquire_chunk()` 再 `memcpy` | 直接写进共享内存，避免"先拷到临时缓冲再拷一次" |
| `set_size()` 必须 ≤ capacity | 允许一条消息只用一部分槽位（变长消息靠它） |
| `payload()` 返回 `const void*` | 类型是你和订阅者之间的约定，Channel 不检查 |

**约束：payload 里的结构体必须是可平凡拷贝的（trivially copyable）。**
`std::string`、`std::vector`、裸指针、虚函数表都不行——它们只在当前进程有效。
需要传变长数据时，用 `set_size` + 在 payload 头部放长度字段，自己管理打包。

> **写者身份（rc15 起强制，rc17 改成对象）**：`publish` 要求本 Channel 持有 publisher 槽位。
> `Channel{config}` 这种本地便利构造会自动持有（内部用 `"local"`），可以直接发；
> 而 `create_with_topology()` 和 `attach()` 出来的 Channel **必须**先
> `acquire_publisher("你的客户端名")`。它返回 `std::unique_ptr<ipc::Publisher>`
> ——Channel + 写者槽位的角色视图，`valid()` 为真才能发，析构或 `release()` 时归还槽位。

---

## 6. 常见坑

| 现象 | 原因 | 处理 |
|---|---|---|
| 读者读到一半就没消息了 | ring 太小，写者把未读的覆盖了 | 加大 `ring_size`，或提高读者速度 |
| `dropped` 一直涨 | 读者落后超过整个 ring | 同上；也可以 `try_read_latest()` 明确丢旧帧 |
| 第一次 `try_read()` 返回 false，第二次才拿到 | 落后太多时先跳到最旧可用位置并返回 false（丢失计入 dropped） | 循环里别把 false 当"没数据"就退出，连续读两次或改用 while 循环 |
| 读到乱码 / 崩溃 | payload 里放了 `std::string`、指针，或两端结构体定义不一致 | 只传 POD；两端用同一个头文件 |
| `subscribe()` 返回 nullptr | `subscriber_size` 用完了 | 加 `subscriber_size`，或检查是否有订阅者没释放 |
| `publish()` 一直 false | 没有写者身份，或上一次 chunk 没提交 | 跨进程场景先 `acquire_publisher`；确认 `Chunk` 已提交或释放 |
| 内存暴涨 | `ring_size × payload_size` 是真实占用的共享内存 | 按"最坏情况"算：32 槽 × 2MB = 64MB |

---

## 7. 自检

答得出来再进第 2 课：

- [ ] `ring_size` 和 `payload_size` 分别决定什么？为什么创建后不能改？
- [ ] 为什么读者必须 `unpin()`？不调用会有什么后果？
- [ ] `try_read()` 和 `try_read_latest()` 的区别是什么？各自适合什么场景？
- [ ] 为什么 payload 里不能放 `std::string`？
- [ ] 一条 topic 同时能有两个 publisher 吗？（答案在第 3 课的错误码表里）

下一课：[02_event_and_synchronized.md](02_event_and_synchronized.md)
