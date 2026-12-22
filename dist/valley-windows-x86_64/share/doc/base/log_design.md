# base log 多后端设计

## 目标

日志前端保持稳定：

```cpp
vINFO(App) << "started";
vINFO_PRT(App, "value=%d", 42);
```

后端支持：

```text
stdout
file
spdlog
tcpip
syslog
```

新增后端不修改 `Logger`、宏和业务代码。

## 分层

```text
Logger
  -> Log_record
  -> Log_system
       -> Sink
            -> Stdout_sink
            -> File_sink
            -> Async_sink -> Tcp_sink
            -> Spdlog_sink
```

### 1. Log_record

```cpp
struct Log_record
{
    Log_severity severity;
    std::chrono::system_clock::time_point timestamp;
    std::uint64_t process_id;
    std::uint64_t thread_id;
    std::string file;
    std::string function;
    int line;
    std::string tag;
    std::string message;
};
```

日志后端只接收完整记录，不再接收固定 256 字节 buffer。

`message` 由前端完成用户格式化；时间、PID/TID、文件、函数、行号、级别和 TAG 由 sink 决定如何输出。

### 2. Sink

```cpp
class Sink
{
public:
    virtual ~Sink() = default;
    virtual void write(const Log_record& record) = 0;
    virtual void flush() = 0;
};
```

约束：

- `write()` 可以被多个线程并发调用；
- 每个 sink 自己负责线程安全；
- `write()` 不应长时间阻塞业务线程；
- 网络、文件后端应使用 `Async_sink`；
- `flush()` 只保证调用时已接收记录被刷出。

`Sink` 使用 `shared_ptr`：

```cpp
using Sink_ptr = std::shared_ptr<Sink>;
```

这样同一条记录可以安全地分发给多个 sink。

### 3. Log_system

```cpp
class Log_system
{
public:
    void set_level(Log_severity level);
    void add_sink(Sink_ptr sink);
    void set_sinks(Sink_group sinks);
    void clear_sinks();

    void send(Log_record record);
    void flush();
    void shutdown();
};
```

特性：

- sink 列表使用 copy-on-write 快照；
- `send()` 只读取快照，不持有注册锁；
- `add_sink()` / `set_sinks()` 使用互斥量修改快照；
- `send()` 捕获 sink 异常，不把后端异常带到业务线程；
- `shutdown()` 执行 flush 并释放 sink。

`Log_context` 保留为兼容门面：

```cpp
base::Log_context::init(base::Log_severity::INFO);
base::Log_context::flush();
base::Log_context::shutdown();
```

## 同步 Sink

### Stdout_sink

```cpp
void write(const Log_record& record) override;
```

使用内部 mutex 保证一行完整输出。

### File_sink

```cpp
File_sink(std::string path, bool append = true);
```

同样使用内部 mutex；`flush()` 调用 `std::ofstream::flush()`。

## 异步 Sink

`Async_sink` 包装任意同步 sink：

```cpp
Async_sink(Sink_ptr inner, Options options);
```

```cpp
struct Options
{
    std::size_t capacity = 4096;
    Overflow overflow = Overflow::DROP_OLDEST;  // 实时默认
};
```

策略：

```text
BLOCK
DROP_OLDEST
DROP_NEWEST
```

语义：

- worker 线程串行调用 inner->write；
- `flush()` 等待队列排空且当前 write 完成，然后调用 inner->flush；
- `shutdown()` 停止接收新记录、排空队列、join worker、flush inner；
- 队列溢出计数通过 `dropped()` 查询。

TCP 后端应使用 `Async_sink`，避免 socket 阻塞业务线程。

## spdlog 后端

spdlog 属于可选依赖，不应进入 `base` 核心。

```text
valley::base_spdlog
```

适配器：

```cpp
class Spdlog_sink final : public Sink
{
public:
    explicit Spdlog_sink(std::shared_ptr<spdlog::logger> logger);

    void write(const Log_record& record) override
    {
        spdlog::source_loc location{
            record.file.c_str(), record.line, record.function.c_str()};
        logger_->log(location, map_level(record.severity), record.message);
    }

    void flush() override { logger_->flush(); }

private:
    std::shared_ptr<spdlog::logger> logger_;
};
```

注意：

- `spdlog` 自带格式时，`Log_record::timestamp` 可能不会自动使用；
- 需要保留原始 timestamp 时，应使用 `spdlog::details::log_msg`；
- spdlog async logger 必须接入 `Log_system::shutdown()`。

实际实现位于：

```text
valley/base/include/log/spdlog_sink.h
```

通过 CMake 选项启用：

```cmake
-DVALLEY_BASE_BUILD_SPDLOG=ON
```

启用后生成 `valley::base_spdlog`，并定义 `VALLEY_BASE_WITH_SPDLOG`。

## TCP 后端

TCP 后端是独立 target：

```text
valley::base_tcp
```

当前实现提供：

```text
include/tcp/tcp_sink.h
tcp/tcp_sink.cpp
```

`Tcp_sink` 是同步 socket sink，推荐外层再包 `Async_sink`。

结构：

```text
Log_system
  -> Async_sink
       -> Tcp_sink
            -> socket / asio
```

`Tcp_sink` 负责：

```text
连接
重连
帧编码
发送
超时
错误回调
```

建议帧格式：

```text
uint32 magic
uint16 version
uint16 type
uint32 payload_size
payload
```

payload 可以使用：

```text
JSON Lines
CBOR
protobuf
```

不要在 `Log_system::send()` 中直接写 socket。

## 生命周期

```cpp
int main()
{
    base::Log_context::init(base::Log_severity::INFO);

    ...

    base::Log_context::shutdown();
}
```

`shutdown()` 必须是幂等的，并且：

```text
flush 所有 sink
停止异步 worker
join 线程
释放 sink
```

不要在静态对象析构阶段打日志；如果必须，调用方应保证 `Log_system` 生命周期覆盖这些对象。

## 兼容性

- 宏名保持不变，但所有入口都要求 TAG：
  - `vTRACE(TAG)` / `vDEBUG(TAG)` / `vINFO(TAG)` / `vWARN(TAG)` / `vERROR(TAG)` / `vFATAL(TAG)`
  - `*_PRT(TAG, ...)`
  - `*_FMT(TAG, ...)`，仅在启用 `VALLEY_BASE_WITH_FMT` 时提供
- `Log_severity` 保持不变；
- `Log_context` 保留；
- `Entry_ptr` 和旧 `Sink::write(Entry_ptr&)` 被移除；
- 已有自定义 sink 需要迁移到：

```cpp
void write(const Log_record& record) override;
```

## CMake

核心：

```cmake
add_library(base STATIC
  log/async_sink.cpp
  log/context.cpp
  log/file_sink.cpp
  log/format.cpp
  log/logger.cpp
  log/log_system.cpp
  log/std_sink.cpp)
```

可选后端：

```text
base_spdlog
base_tcp
```

不把 spdlog、asio、socket 依赖放进 `base`。

## ADLOG 配置与轮转

### 配置

默认读取：

```text
log_config.json
```

也可以指定：

```bash
vLOG_CONFIG=/etc/log_config.json
```

示例：

```json
{
  "path": "logs",
  "max_size": 10485760,
  "max_files": 5,
  "level": "info",
  "console": false
}
```

环境变量优先于配置文件：

```text
vLOG_DIR
vLOG_MAX_SIZE
vLOG_MAX_FILES
vLOG_LEVEL
vLOG_CONSOLE
vLOG_CONFIG
```

### 初始化

```cpp
base::Log_context::init_from_config();
```

运行中修改级别：

```cpp
base::Log_context::set_level(base::Log_severity::DEBUG);
```

### vINFO_FMT 与 fmt

`vINFO_FMT` 使用 fmt 的 `{}` 语法：

```cpp
#include "base/log/log_fmt.h"

vINFO_FMT(ParamServer, "value={} count={}", value, count);
```

fmt 不是 base 核心的默认依赖。启用方式：

```cmake
-DVALLEY_BASE_WITH_FMT=ON
```

启用后生成：

```text
valley::base_fmt
```

它只链接：

```text
base + fmt::fmt
```

因此 fmt 不会进入 `base` 核心。

C++20 且标准库提供 `<format>` 时，可改用：

```cmake
-DVALLEY_BASE_WITH_STD_FORMAT=ON
```

生成 `valley::base_std_format`。

不启用时 `vINFO_FMT` 不存在，其他日志入口不受影响。

### TAG

```cpp
vINFO(ParamServer) << "started";
vWARN(ParamServer) << "slow";
```

输出字段：

```text
Date PID TID FILE Function Line Level TAG message
```

### 轮转

不同 TAG 使用不同文件：

```text
<process>_<tag>.log
```

超过 `max_size` 后：

```text
<process>_<tag>_<sequence>_<date>.log.gz
```

每个 TAG 保持文件总数不超过 `max_files`，超过时删除最旧的压缩文件。

如果构建时找到 zlib，则使用 zlib gzip；否则使用合法的 gzip stored 格式作为回退。

## 测试建议

1. 默认 stdout；
2. stdout + file 多 sink fan-out；
3. Async_sink 队列、flush、shutdown；
4. DROP_OLDEST / DROP_NEWEST 计数；
5. spdlog adapter；
6. TCP 断线重连和队列丢弃；
7. 退出时 flush 不丢最后一条日志；
8. 多线程并发写。
