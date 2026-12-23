// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"
#include "ipc/roles.h"

// 运行时容量版通道：内部类型，不安装；公开面只暴露角色对象。

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ipc {

class Publisher;

class Channel;

namespace detail {
struct Channel_access
{
    static Channel& channel(Subscriber& subscriber) noexcept;
    static const Channel& channel(const Subscriber& subscriber) noexcept;
    static void set_unlock_dispatcher(
        Channel& channel,
        std::function<void(std::function<void()>)> dispatcher);
};
}


class LIBVALLEY_IPC_EXPORT Channel {
public:
    using Value = std::uint64_t;

    // 12：v4 root + robust slot；Owner_slot 增加 owner_tid，Header 仍只保留
    // 单一 write_index 提交点。
    static constexpr std::uint32_t FORMAT_VERSION = 13;
    static constexpr std::size_t MAX_SUBSCRIBERS = 16;
    static constexpr std::size_t SUBSCRIBER_NAME_SIZE = 32;

public:

    struct Config {
        std::size_t ring_size = 1024;
        std::size_t subscriber_size = 16;
        // 0 表示旧版 scalar 模式；>0 时为每个 slot 附带固定 payload chunk。
        std::size_t payload_size = 0;
    };

    struct Stats {
        std::uint64_t published = 0;
        std::uint64_t committed = 0;
        std::uint64_t oldest_position = 0;
        std::uint64_t last_publish_time_ns = 0;
        std::uint64_t publish_failures = 0;
        std::uint64_t recovered = 0;
        std::size_t capacity = 0;
        std::size_t payload_size = 0;
    };

    struct Subscriber_stats {
        std::uint64_t cursor = 0;
        std::uint64_t dropped = 0;
        // 槽位代号；每次 allocate/release 都推进，用于让旧 Reader 失效。
        std::uint64_t generation = 0;
    };

    struct Subscriber_metrics_snapshot {
        std::uint64_t heartbeat = 0;
        std::uint64_t last_seen_ns = 0;
        std::uint64_t pid = 0;
        std::uint32_t flags = 0;
    };

    Channel();
    explicit Channel(const Config& config);
    ~Channel();

    Channel(Channel&&) noexcept;
    Channel& operator=(Channel&&) noexcept;

    Channel(const Channel&)            = delete;
    Channel& operator=(const Channel&) = delete;

    using Reader = ipc::Reader;
    using Subscriber = ipc::Subscriber;
    using Chunk = ipc::Chunk;

private:
    friend struct detail::Channel_access;
    struct Impl;

    using Unlock_task = std::function<void()>;
    using Unlock_dispatcher = std::function<void(Unlock_task)>;

public:
    [[nodiscard]] static constexpr std::size_t shared_alignment() noexcept
    {
        return 64;
    }

    [[nodiscard]] static constexpr bool valid_config(const Config& config) noexcept
    {
        return config.ring_size > 1 &&
               config.ring_size <= static_cast<std::size_t>(UINT32_MAX) &&
               config.subscriber_size > 0 && config.subscriber_size <= MAX_SUBSCRIBERS &&
               config.payload_size <= static_cast<std::size_t>(UINT32_MAX);
    }

    [[nodiscard]] static std::size_t shared_size(const Config& config) noexcept;

    // v4：创建带 topology/root slot 的 region。subscriber_names 必须与
    // config.subscriber_size 等长；lock_prefix 只用于生成 robust mutex 锁名。
    [[nodiscard]] static std::optional<Channel> create_with_topology(
        void* region, std::size_t size, const Config& config,
        const std::vector<std::string>& subscriber_names,
        std::uint64_t topology_digest,
        std::string_view lock_prefix);
    [[nodiscard]] static std::optional<Channel> attach(void* region,
                                                       std::size_t size);

    // 动态分配最早空闲槽位。
    [[nodiscard]] std::unique_ptr<Subscriber> subscribe(bool from_latest = false);
    [[nodiscard]] std::unique_ptr<Subscriber> subscribe_at(std::uint64_t position);
    // 绑定 supervisor 分配的稳定槽位（0-based）；槽位已占用时返回 nullptr。
    [[nodiscard]] std::unique_ptr<Subscriber> subscribe_slot(
        std::size_t index, bool from_latest = false);

    // 需要本 Channel 已持有 publisher slot（或由 create/own 创建）。
    [[nodiscard]] bool publish(const Value& value,
                               std::uint64_t publish_time_ns = 0) noexcept;
    // 先预留一个 chunk，调用方填写后再提交，避免一次额外拷贝。
    // Chunk 存活期间 Channel 不能 move/销毁；set_size 必须 <= capacity。
    [[nodiscard]] std::optional<Chunk> acquire_chunk();
    [[nodiscard]] bool publish(Chunk&& chunk) noexcept;

    // 获取 publisher slot；已有活 owner 时返回 nullptr。
    // owner-died 的 slot 由 RECOVERED 路径回收。
    [[nodiscard]] std::unique_ptr<Publisher> acquire_publisher(
        const std::string& client_name);

    // 只表示布局有效；publish 还要求本 Channel 已持有 publisher slot。
    [[nodiscard]] bool publisher_valid() const noexcept;
    [[nodiscard]] std::uint64_t write_pos() const noexcept;
    [[nodiscard]] std::uint64_t last_publish_time_ns() const noexcept;
    [[nodiscard]] Stats stats() const noexcept;

    [[nodiscard]] std::size_t capacity() const noexcept;
    [[nodiscard]] std::size_t subscriber_size() const noexcept;
    [[nodiscard]] std::size_t payload_size() const noexcept;
    [[nodiscard]] std::uint64_t oldest_position() const noexcept;
    [[nodiscard]] std::uint64_t oldest_time_ns() const noexcept;
    [[nodiscard]] std::uint64_t publish_failures() const noexcept;
    [[nodiscard]] std::uint64_t recovery_count() const noexcept;

    // 返回第一个 publish_time >= time_ns 的逻辑位置；过旧返回最旧可用位置。
    [[nodiscard]] std::optional<std::uint64_t> position_at_time(
        std::uint64_t time_ns) const noexcept;

    // 在当前 ring 内查找与 time_ns 偏差最小的已提交帧（publish_time != 0）；
    // 用于多相机等按目标时间近似对齐，不等待未来帧。偏差超过 tolerance_ns
    // 时返回 nullopt，等距时优先时间戳更早的帧。
    [[nodiscard]] std::optional<std::uint64_t> nearest_position_at_time(
        std::uint64_t time_ns, std::uint64_t tolerance_ns) const noexcept;

private:
    friend class ipc::Reader;
    friend class ipc::Subscriber;
    friend class ipc::Chunk;
    friend class Publisher;

    friend class Channel_advanced;

    // supervisor/监控接口，仅 Channel_advanced 暴露。
    [[nodiscard]] std::size_t reclaim_dead_slots() noexcept;
    [[nodiscard]] std::uint64_t topology_digest() const noexcept;
    [[nodiscard]] const char* subscriber_name(std::size_t index) const noexcept;
    [[nodiscard]] std::optional<Subscriber_stats> subscriber_stats(
        std::size_t index) const noexcept;
    [[nodiscard]] std::optional<Subscriber_metrics_snapshot> subscriber_metrics(
        std::size_t index) const noexcept;
    void update_subscriber_metrics(std::size_t index, std::uint64_t pid,
                                   std::uint64_t last_seen_ns) noexcept;

    explicit Channel(std::shared_ptr<Impl> impl);

    [[nodiscard]] std::unique_ptr<Reader> make_reader(Subscriber& subscriber);
    void release_chunk(Chunk& chunk) noexcept;

    std::shared_ptr<Impl> impl_;
    bool chunk_outstanding_ = false;
};

}  // namespace ipc
