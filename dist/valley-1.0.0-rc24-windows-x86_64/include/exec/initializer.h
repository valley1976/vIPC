// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"
#include "ipc/roles.h"
#include "exec/workset_runtime.hpp"
#include "ipc/workset.hpp"
#include "ipc/synchronized.h"
#include "ipc/seqlock.hpp"
#include "exec/periodic_metrics.hpp"
#include "exec/config.h"
#include "exec/cyclic_task.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ipc {
class Channel; 
class Notification;
class Event;
}

namespace exec {

enum class Model {
    BROKER,
    SUPERVISOR,
    BOTH
};

struct Initializer_options {
    Model mode = Model::BROKER;
    // supervisor 配置路径；SUPERVISOR/BOTH 必填。
    std::string config_path;
    // Broker/Supervisor 共用 application 名。
    std::string application;
    std::string socket_dir = "/tmp";
    std::string client_name = "valley";
    bool monitor = false;
    bool ha_enabled = true;
    bool takeover = false;
};

struct Shared_region_view
{
    void* data = nullptr;
    std::size_t size = 0;
    // application + shared 名称；同时作为 Synchronized<T> 的 mutex 名称。
    std::string name;

    [[nodiscard]] bool valid() const noexcept
    {
        return data != nullptr && size > 0;
    }
};


// Publisher 直接包装 ipc::Publisher，隐藏内部实现。
class LIBVALLEY_EXEC_EXPORT Publisher
{
public:
    Publisher();
    ~Publisher();

    Publisher(const Publisher&)            = delete;
    Publisher& operator=(const Publisher&) = delete;
    Publisher(Publisher&&) noexcept;
    Publisher& operator=(Publisher&&) noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] bool publish(const void* data, std::size_t size,
                               std::uint64_t publish_time_ns = 0) noexcept;
    [[nodiscard]] std::optional<ipc::Chunk> acquire_chunk();
    [[nodiscard]] bool publish(ipc::Chunk&& chunk) noexcept;

    static std::shared_ptr<Publisher> acquire(const std::string& topic);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

enum class Publisher_handoff_result
{
    RESERVED,
    ALREADY_OWNER,
    UNKNOWN_TOPIC,
    BUSY,
    UNSUPPORTED,
    NOT_AUTHORIZED,
    OWNER_MISMATCH,
    TIMEOUT,
    FAILED
};

enum class Publisher_detach_result
{
    RELEASED,
    NOT_OWNER,
    BUSY,
    TIMEOUT,
    FAILED
};

enum class Publisher_release_result
{
    OK,
    BUSY,
    FAILED
};

using Publisher_release_handler =
    std::function<Publisher_release_result(const std::string& topic)>;

// 由生产过程注册；Broker 收到 supervisor 释放请求时在 handoff worker 上调用。
// handler 不得等待调用 Broker::stop() 的线程；stop() 会等待在途 handler 返回。
LIBVALLEY_EXEC_EXPORT void set_publisher_release_handler(
    Publisher_release_handler handler);

// 由 requester 调用；等待 owner release 和 reservation。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT Publisher_handoff_result
request_publisher_handoff(const std::string& topic,
                          std::chrono::milliseconds timeout);

// 当前 owner 停止发布并释放本地 publisher 后，清除 supervisor owner 记录。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT Publisher_detach_result detach_publisher(
    const std::string& topic,
    std::chrono::milliseconds timeout);

// 创建并启动 Broker/Supervisor；不进入阻塞循环。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT bool initialize(
    const Initializer_options& options);

// 停止 initialize() 启动的 Broker/Supervisor；可重复调用。调用方应在释放
// acquire_*() 返回句柄之后再调用。
LIBVALLEY_EXEC_EXPORT void shutdown();

// 获取已 attach 的 Channel/Publisher/Subscriber/Notification；调用前必须先 initialize()。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<Publisher>
acquire_publisher(const std::string& topic);

class Subscriber;

class LIBVALLEY_EXEC_EXPORT Subscriber
{
public:
    Subscriber();
    ~Subscriber();

    Subscriber(const Subscriber&)            = delete;
    Subscriber& operator=(const Subscriber&) = delete;
    Subscriber(Subscriber&&) noexcept;
    Subscriber& operator=(Subscriber&&) noexcept;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] ipc::Channel* channel() const noexcept;
    [[nodiscard]] ipc::Reader* make_reader();
    void skip_to_latest() noexcept;
    // 将底层 ipc::Subscriber 所有权转交调用方；释放后本对象不再有效。
    [[nodiscard]] std::unique_ptr<ipc::Subscriber> release_ipc_subscriber() noexcept;

    static std::unique_ptr<Subscriber> acquire(const std::string& topic,
                                               const std::string& name);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::unique_ptr<Subscriber>
acquire_subscriber(const std::string& topic,
                   const std::string& subscriber_name);

// 高级入口：原始字节视图，不提供锁保护。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT Shared_region_view
acquire_raw_shared(const std::string& name);

// 在 shared region 上初始化 Synchronized<T>；只能成功一次。
template<typename T, typename... Args>
[[nodiscard]] ipc::Synchronized<T>
create_shared(const std::string& name, Args&&... args)
{
    const auto raw = acquire_raw_shared(name);
    if (!raw.valid())
        throw std::runtime_error{"create_shared: region unavailable"};
    typename ipc::Synchronized<T>::Options options;
    options.mutex_name = raw.name;
    return ipc::Synchronized<T>::create(
        ipc::Region_view{raw.data, raw.size, raw.name}, std::move(options),
        std::forward<Args>(args)...);
}

// 打开已初始化的 Synchronized<T>；未初始化时抛异常，不自动创建。
namespace detail {
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<void>
share_seqlock_writer(const std::string& name,
                     const std::function<std::shared_ptr<void>()>& create);
}

template<typename T>
[[nodiscard]] std::shared_ptr<ipc::Seqlock_writer<T>>
create_seqlock(const std::string& name, T initial)
{
    const auto raw = acquire_raw_shared(name);
    if (!raw.valid())
        throw std::runtime_error{"create_seqlock: region unavailable"};
    auto factory = [raw, initial = std::move(initial)]() mutable
        -> std::shared_ptr<void> {
        return std::shared_ptr<void>(
            ipc::Seqlock<T>::create(
                ipc::Region_view{raw.data, raw.size, raw.name},
                raw.name, std::move(initial)));
    };
    auto writer = detail::share_seqlock_writer(name, factory);
    return std::static_pointer_cast<ipc::Seqlock_writer<T>>(writer);
}

template<typename T>
[[nodiscard]] std::shared_ptr<ipc::Seqlock_writer<T>>
acquire_seqlock_writer(const std::string& name)
{
    const auto raw = acquire_raw_shared(name);
    if (!raw.valid())
        throw std::runtime_error{"acquire_seqlock_writer<T>: region unavailable"};
    auto factory = [raw]() -> std::shared_ptr<void> {
        return std::shared_ptr<void>(
            ipc::Seqlock<T>::acquire_writer(
                ipc::Region_view{raw.data, raw.size, raw.name}, raw.name));
    };
    auto writer = detail::share_seqlock_writer(name, factory);
    return std::static_pointer_cast<ipc::Seqlock_writer<T>>(writer);
}

template<typename T>
[[nodiscard]] ipc::Seqlock<T>
acquire_seqlock(const std::string& name)
{
    const auto raw = acquire_raw_shared(name);
    if (!raw.valid())
        throw std::runtime_error{"acquire_seqlock<T>: region unavailable"};
    return ipc::Seqlock<T>::open(
        ipc::Region_view{raw.data, raw.size, raw.name});
}

template<typename T>
[[nodiscard]] ipc::Synchronized<T>
acquire_shared(const std::string& name)
{
    const auto raw = acquire_raw_shared(name);
    if (!raw.valid())
        throw std::runtime_error{"acquire_shared<T>: region unavailable"};
    typename ipc::Synchronized<T>::Options options;
    options.mutex_name = raw.name;
    return ipc::Synchronized<T>::open(
        ipc::Region_view{raw.data, raw.size, raw.name}, std::move(options));
}
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<Periodic_stats_writer>
acquire_periodic_stats(const std::string& name,
                       std::chrono::nanoseconds period,
                       std::chrono::nanoseconds deadline);

[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::string
periodic_metrics_shm();

[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<ipc::Notification>
acquire_notification(const std::string& name);
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<ipc::Event>
acquire_event(const std::string& name,
              const std::string& event_name);

// 通过 Broker 代理 supervisor 的 workset attach；返回对象由 initializer
// 持有底层 shm 映射的生命周期。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT Workset_executor
acquire_workset_executor(const std::string& workset);
[[nodiscard]] LIBVALLEY_EXEC_EXPORT Task acquire_task(
    const std::string& workset, const std::string& task);


}  // namespace exec
