// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"

// Channel 的高级接口：subscriber 观测。
// owner/attach 关系由 supervisor 维护，Channel 本身不再提供 reclaim 协议。

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ipc/channel.h"

namespace ipc {

class Channel_advanced
{
public:
    explicit Channel_advanced(Channel& channel) noexcept : channel_{channel} {}

    [[nodiscard]] std::uint64_t topology_digest() const noexcept
    {
        return channel_.topology_digest();
    }

    [[nodiscard]] const char* subscriber_name(std::size_t index) const noexcept
    {
        return channel_.subscriber_name(index);
    }

    [[nodiscard]] std::size_t reclaim_dead_slots() noexcept
    {
        return channel_.reclaim_dead_slots();
    }

    [[nodiscard]] std::optional<Channel::Subscriber_stats> subscriber_stats(
        std::size_t index) const noexcept
    {
        return channel_.subscriber_stats(index);
    }

    [[nodiscard]] std::optional<Channel::Subscriber_metrics_snapshot>
    subscriber_metrics(std::size_t index) const noexcept
    {
        return channel_.subscriber_metrics(index);
    }

    void update_subscriber_metrics(std::size_t index, std::uint64_t pid,
                                   std::uint64_t last_seen_ns) noexcept
    {
        channel_.update_subscriber_metrics(index, pid, last_seen_ns);
    }

private:
    Channel& channel_;
};

}  // namespace ipc
