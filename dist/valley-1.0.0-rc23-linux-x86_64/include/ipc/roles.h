// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

namespace ipc {

class Channel;
class Reader;

namespace detail {
struct Channel_access;
}

using Value = std::uint64_t;

// 角色对象：持有即代表占用成功；不暴露 Channel。
class LIBVALLEY_IPC_EXPORT Chunk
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

class LIBVALLEY_IPC_EXPORT Subscriber
{
public:
    ~Subscriber();

    Subscriber(const Subscriber&)            = delete;
    Subscriber& operator=(const Subscriber&) = delete;
    Subscriber(Subscriber&&)                 = delete;
    Subscriber& operator=(Subscriber&&)      = delete;

    [[nodiscard]] Reader* make_reader();
    [[nodiscard]] std::size_t reader_count() const noexcept;
    void skip_to_latest() noexcept;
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
};

class LIBVALLEY_IPC_EXPORT Reader
{
public:
    Reader(const Reader&)            = delete;
    Reader& operator=(const Reader&) = delete;
    Reader(Reader&&)                 = delete;
    Reader& operator=(Reader&&)      = delete;

    [[nodiscard]] bool try_read() noexcept;
    [[nodiscard]] bool try_read_latest() noexcept;
    [[nodiscard]] bool try_read_nth_latest(std::uint64_t n) noexcept;
    [[nodiscard]] bool seek(std::uint64_t position) noexcept;
    // 在容差内定位最近帧并 seek；无匹配返回 false 且不移动游标；
    // 无匹配不清除当前 pin。命中后目标位置仍可能因 ring 覆盖被 clamp；
    // clamp 失败返回 false，但已清除当前 pin 并将游标移到 clamp 后的位置。
    [[nodiscard]] bool seek_nearest_at_time(std::uint64_t time_ns,
                                            std::uint64_t tolerance_ns) noexcept;
    void unpin() noexcept;
    [[nodiscard]] bool has_value() const noexcept;
    [[nodiscard]] const Value& value() const noexcept;
    [[nodiscard]] const void* payload() const noexcept;
    [[nodiscard]] std::size_t payload_size() const noexcept;
    [[nodiscard]] std::uint64_t publish_time_ns() const noexcept;
    ~Reader();

    template <typename Fn>
    [[nodiscard]] std::size_t try_read_recent(std::size_t max_n,
                                              Fn&& process) noexcept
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

    explicit Reader(std::unique_ptr<Impl> impl);

    [[nodiscard]] std::size_t read_recent(std::size_t max_n, void* context,
                                          Recent_callback process) noexcept;

    std::unique_ptr<Impl> impl_;
};

}  // namespace ipc
