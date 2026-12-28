// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "data/export.h"
#include "time/time.h"

namespace data {

enum class Replay_state
{
    OPEN,
    PLAYING,
    PAUSED,
    FINISHED,
    STOPPED,
    ERROR
};

enum class Replay_time_mode
{
    REBASE,
    PRESERVE
};

struct Replay_channel_info
{
    std::string topic;
    std::string message_encoding;
};

// 回调期间有效的只读视图；data 指向 MCAP 原始 payload。
struct Replay_message
{
    std::string_view topic;
    std::string_view message_encoding;
    const std::byte* data = nullptr;
    std::size_t size = 0;
    std::uint64_t log_time_ns = 0;
    // 已按 Replay_time_mode 计算的目标 Channel 时间戳。
    std::uint64_t publish_time_ns = 0;
};

using Replay_publish = std::function<bool(const Replay_message&)>;

struct Replay_options
{
    std::vector<std::string> files;
    std::vector<std::string> manifests;
    // 只有同时只传入一个 manifest 时才允许开启。
    bool manifest_trigger_scope = false;
    // 非空时只选择这些源 topic；manifest Trigger scope 的默认值被它覆盖。
    std::vector<std::string> topics;
    std::optional<std::uint64_t> start_ns;
    std::optional<std::uint64_t> end_ns;
    double rate = 1.0;
    bool loop = false;
    bool skip_unknown_topics = false;
    Replay_time_mode time_mode = Replay_time_mode::REBASE;
    // 测试/嵌入时钟；默认使用系统 UTC + steady。
    time_::Clock_source clock_source{};
};

struct Replay_status
{
    Replay_state state = Replay_state::STOPPED;
    std::uint64_t position_ns = 0;
    std::uint64_t start_ns = 0;
    std::uint64_t end_ns = 0;
    double rate = 1.0;
    bool loop = false;
    std::uint64_t messages_read = 0;
    std::uint64_t messages_published = 0;
    std::uint64_t messages_skipped = 0;
    std::uint64_t publish_failures = 0;
    std::uint64_t loops = 0;
    std::string error;
};

// MCAP 回放引擎。控制方法和 update_time_sync 线程安全；sink 回调只由内部工作线程
// 调用，回调内不得调用 play/pause/seek/stop。
class LIBVALLEY_DATA_EXPORT Mcap_replay
{
public:
    [[nodiscard]] static std::unique_ptr<Mcap_replay> open(
        const Replay_options& options, std::string& error);
    ~Mcap_replay();

    Mcap_replay(const Mcap_replay&) = delete;
    Mcap_replay& operator=(const Mcap_replay&) = delete;

    // 返回选中的源 channel；在第一次 play 前绑定 sink。
    [[nodiscard]] const std::vector<Replay_channel_info>& channels() const;
    [[nodiscard]] bool bind_topic(const std::string& topic,
                                  Replay_publish publish);
    // OPEN/PAUSED 进入 PLAYING；FINISHED/STOPPED/ERROR 返回 false。
    [[nodiscard]] bool play();
    // 暂停会等待工作线程退出，返回后不再调用 sink。
    [[nodiscard]] bool pause();
    // 绝对 logTime 定位；范围外返回 false。FINISHED 下定位进入 PAUSED。
    [[nodiscard]] bool seek(std::uint64_t log_time_ns);
    [[nodiscard]] bool set_rate(double rate);
    [[nodiscard]] bool set_loop(bool loop);
    // 停止并 join 工作线程；返回后不再调用 sink，可重复调用。
    void stop();
    [[nodiscard]] Replay_status status() const;
    // 由外部时间同步服务更新；只影响之后建立的 REBASE 锚点。
    void update_time_sync(const time_::Time_sync_status& status,
                          std::int64_t max_adjust_ns = 0);

private:
    struct Impl;
    explicit Mcap_replay(std::unique_ptr<Impl> impl) noexcept;

    std::unique_ptr<Impl> impl_;
};

}  // namespace data
