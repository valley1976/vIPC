// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"

#include "ipc/roles.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace ipc {

// Channel + publisher slot 的角色视图；不依赖 Broker/Supervisor。
// 契约：Channel 生命周期必须覆盖 Publisher；Publisher 不拥有 Channel。
class LIBVALLEY_IPC_EXPORT Publisher
{
public:
    // 抢占 publisher slot；失败返回 nullptr，不暴露 publisher slot。
    [[nodiscard]] static std::unique_ptr<Publisher> acquire(
        Channel& channel, const std::string& client_name);

    ~Publisher();

    // 提前释放 publisher slot；之后 valid() == false。
    void release() noexcept;

    Publisher(const Publisher&)            = delete;
    Publisher& operator=(const Publisher&) = delete;
    Publisher(Publisher&&) noexcept        = default;
    Publisher& operator=(Publisher&&) noexcept = default;

    [[nodiscard]] bool valid() const noexcept
    {
        return channel_ != nullptr && release_ != nullptr;
    }

    [[nodiscard]] bool publish(Value value,
                               std::uint64_t publish_time_ns = 0) noexcept;

    [[nodiscard]] bool publish(const void* data, std::size_t size,
                               std::uint64_t publish_time_ns = 0) noexcept;

    [[nodiscard]] std::optional<Chunk> acquire_chunk();
    [[nodiscard]] bool publish(Chunk&& chunk) noexcept;

private:
    friend class Channel;

    Publisher(std::shared_ptr<Channel> channel,
              std::function<void()> release) noexcept
        : channel_(std::move(channel))
        , release_(std::move(release))
    {
    }

    std::shared_ptr<Channel> channel_;
    std::function<void()> release_;
};

}  // namespace ipc
