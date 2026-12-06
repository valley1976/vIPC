// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"

// 运行时容量版单生产者/多订阅者通道：公开 API。
// 实现与 References 布局在 ipc/src/ 下，不对外暴露。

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

namespace detail {
struct Channel_access;
}


class LIBVALLEY_IPC_EXPORT Channel {
public:
    using Value = std::uint64_t;

    // 12：v4 root + robust slot；Owner_slot 增加 owner_tid，Header 仍只保留
    // 单一 write_index 提交点。
    static constexpr std::uint32_t FORMAT_VERSION = 12;
    static constexpr std::size_t MAX_SUBSCRIBERS = 63;
    static constexpr std::size_t SUBSCRIBER_NAME_SIZE = 32;

private:
    static constexpr std::size_t SLOT_ALIGN = 64;
    static constexpr std::size_t CACHE_LINE = 64;
    static constexpr std::size_t OWNER_SLOT_SIZE = 192;
    static constexpr std::size_t ROOT_SIZE = 14400;

public:

    struct Config {
        std::size_t ring_size = 1024;
        std::size_t subscriber_size = 63;
        // 0 表示旧版 scalar 模式；>0 时为每个 slot 附带固定 payload chunk。
        std::size_t payload_size = 0;
    };

    struct Stats {
        std::uint64_t published = 0;
        std::uint64_t committed = 0;
        std::uint64_t oldest_position = 0;
        std::uint64_t last_publish_time_ns = 0;
        std::uint64_t publish_failures = 0;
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

    class Reader;
    class Subscriber;
    class Chunk;

private:
    friend struct detail::Channel_access;
    struct Impl;

    using Unlock_task = std::function<void()>;
    using Unlock_dispatcher = std::function<void(Unlock_task)>;

public:
public:
    [[nodiscard]] static constexpr std::size_t shared_alignment() noexcept
    {
        return SLOT_ALIGN;
    }

    [[nodiscard]] static constexpr bool valid_config(const Config& config) noexcept
    {
        return config.ring_size > 1 &&
               config.ring_size <= static_cast<std::size_t>(UINT32_MAX) &&
               config.subscriber_size > 0 && config.subscriber_size <= 63 &&
               config.payload_size <= static_cast<std::size_t>(UINT32_MAX);
    }

    [[nodiscard]] static constexpr std::size_t shared_size(
        const Config& config) noexcept
    {
        if (!valid_config(config))
            return 0;
        // 与 ipc/src/channel_impl.h 的 Header/Subscriber_state/Slot 布局一致。
        // Header 只保留数据面字段：magic/尺寸 + commit/write/bits/pins/
        // magic/尺寸 + write_index/subscriber_bits/active_pins/
        // publish_failures，共 5 条 cache line。
        constexpr std::size_t HEADER_SIZE = 5 * CACHE_LINE;
        constexpr std::size_t SUBSCRIBER_SIZE = CACHE_LINE;
        constexpr std::size_t SUBSCRIBER_METRICS_SIZE = CACHE_LINE;
        constexpr std::size_t SLOT_SIZE = CACHE_LINE;
        if (config.payload_size >
            (std::numeric_limits<std::size_t>::max)() - (SLOT_ALIGN - 1))
            return 0;
        const std::size_t chunk_stride =
            (config.payload_size + SLOT_ALIGN - 1) & ~(SLOT_ALIGN - 1);

        constexpr std::size_t MAX_SIZE =
            (std::numeric_limits<std::size_t>::max)();
        if (config.subscriber_size >
            (MAX_SIZE - HEADER_SIZE - ROOT_SIZE) /
                (SUBSCRIBER_SIZE + SUBSCRIBER_METRICS_SIZE))
            return 0;
        const std::size_t base = HEADER_SIZE + ROOT_SIZE +
            config.subscriber_size * (SUBSCRIBER_SIZE + SUBSCRIBER_METRICS_SIZE);
        if (chunk_stride > MAX_SIZE - SLOT_SIZE)
            return 0;
        const std::size_t per_slot = SLOT_SIZE + chunk_stride;
        if (per_slot != 0 && config.ring_size > (MAX_SIZE - base) / per_slot)
            return 0;
        return base + config.ring_size * per_slot;
    }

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

    // 返回第一个 publish_time >= time_ns 的逻辑位置；过旧返回最旧可用位置。
    [[nodiscard]] std::optional<std::uint64_t> position_at_time(
        std::uint64_t time_ns) const noexcept;

private:
    friend class Reader;
    friend class Subscriber;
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

class Publisher;

namespace detail {
struct Channel_access;
}


class LIBVALLEY_IPC_EXPORT Channel::Chunk
{
public:
    ~Chunk();

    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;
    Chunk(Chunk&& orig) noexcept;
    Chunk& operator=(Chunk&& orig) noexcept;

    [[nodiscard]] void* data() noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;
    [[nodiscard]] std::size_t size() const noexcept;

    void set_size(std::size_t size);
    void set_publish_time_ns(std::uint64_t time_ns) noexcept;
    [[nodiscard]] std::uint64_t publish_time_ns() const noexcept;

private:
    friend class Channel;

    Chunk(Channel& owner, void* data, std::size_t capacity,
          std::uint64_t position) noexcept;

    Channel* owner_ = nullptr;
    void* data_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t size_ = 0;
    std::uint64_t position_ = 0;
    std::uint64_t publish_time_ns_ = 0;
    bool valid_ = false;
};

class Publisher;

namespace detail {
struct Channel_access;
}


class LIBVALLEY_IPC_EXPORT Channel::Subscriber {
public:
    ~Subscriber();

    Subscriber(const Subscriber&)            = delete;
    Subscriber& operator=(const Subscriber&) = delete;
    Subscriber(Subscriber&&)                 = delete;
    Subscriber& operator=(Subscriber&&)      = delete;

    // Reader 由 Subscriber 独占持有；返回非拥有指针，外部不可 delete。
    [[nodiscard]] Reader* make_reader();
    [[nodiscard]] std::size_t reader_count() const noexcept;
    [[nodiscard]] Channel& channel() noexcept;
    [[nodiscard]] const Channel& channel() const noexcept;
    void skip_to_latest() noexcept;
    // 槽位仍属于本 Subscriber；被 supervisor 释放后返回 false。
    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] std::uint64_t cursor() const noexcept;
    [[nodiscard]] std::uint64_t dropped() const noexcept;

private:
    friend struct detail::Channel_access;
    struct Impl;
    friend class Channel;

    Subscriber(Channel& parent, std::unique_ptr<Impl> impl);

    Channel* parent_ = nullptr;
    std::unique_ptr<Impl> impl_;
    std::vector<std::unique_ptr<Reader>> readers_;
    bool chunk_outstanding_ = false;
};

class Publisher;

namespace detail {
struct Channel_access;
}


class LIBVALLEY_IPC_EXPORT Channel::Reader {
public:
    Reader(const Reader&)            = delete;
    Reader& operator=(const Reader&) = delete;
    Reader(Reader&&)                 = delete;
    Reader& operator=(Reader&&)      = delete;

    [[nodiscard]] bool try_read() noexcept;
    [[nodiscard]] bool try_read_latest() noexcept;
    [[nodiscard]] bool try_read_nth_latest(std::uint64_t n) noexcept;
    [[nodiscard]] bool seek(std::uint64_t position) noexcept;
    void unpin() noexcept;
    [[nodiscard]] bool has_value() const noexcept;
    [[nodiscard]] const Value& value() const noexcept;
    [[nodiscard]] const void* payload() const noexcept;
    [[nodiscard]] std::size_t payload_size() const noexcept;
    [[nodiscard]] std::uint64_t publish_time_ns() const noexcept;

    template <typename Fn>
    [[nodiscard]] std::size_t try_read_recent(std::size_t max_n, Fn&& process) noexcept
    {
        static_assert(std::is_nothrow_invocable_v<Fn&, const Value&>,
                      "process must be noexcept");
        if (max_n == 0)
            return 0;
        Fn* fn = std::addressof(process);
        return read_recent(max_n, fn,
                           [](void* context, const Value& value) noexcept {
                               (*static_cast<Fn*>(context))(value);
                           });
    }

private:
    using Recent_callback = void (*)(void*, const Value&) noexcept;
    struct Impl;
    friend class Channel;
    friend struct std::default_delete<Reader>;

    explicit Reader(std::unique_ptr<Impl> impl);
    ~Reader();

    [[nodiscard]] std::size_t read_recent(std::size_t max_n, void* context,
                                          Recent_callback process) noexcept;

    std::unique_ptr<Impl> impl_;
    bool chunk_outstanding_ = false;
};

}  // namespace ipc
