// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"
#include "exec/periodic_metrics.hpp"

// 周期任务循环：严格周期 + 停止 + 统计。
//
//   exec::Cyclic_task task(cfg, task_fn);
//   task.run();       // 阻塞运行，直到 stop() 或任务抛异常
//
// 公开头只依赖标准库；周期定时器、Signals 等实现细节在 exec/src/ 下。

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>

namespace exec {

class LIBVALLEY_EXEC_EXPORT Cyclic_task
{
public:
    struct Config
    {
        std::chrono::nanoseconds period{std::chrono::milliseconds(10)};
        std::optional<std::chrono::nanoseconds> deadline{std::nullopt};
        // nullopt = 首次唤醒时刻作为网格起点
        std::optional<std::int64_t> epoch_ns{std::nullopt};
        std::string                 name;
        // 尾部自旋窗口（纳秒）：睡眠误差被限制在该窗口内，0 = 纯睡眠
        std::int64_t                spin_ns{0};
        // 在 run() 开头调用一次（绑核、SCHED_FIFO、mlockall 等）
        std::function<void()>       thread_setup;
        // 线程亲和性与优先级；-1 / 空表示不设置。
        int                         affinity = -1;
        std::string                 priority;
        // 共享内存统计槽；为空时不统计。
        std::shared_ptr<Periodic_stats_writer> stats_writer;
    };

    struct Stats
    {
        static constexpr std::size_t HISTOGRAM_BINS = 32;

        std::uint64_t ticks     = 0;   // 已执行周期数
        std::uint64_t misses    = 0;   // 累计错失相位
        std::int64_t  wake_max  = 0;   // 最大唤醒偏差（ns）
        std::int64_t  wake_last = 0;   // 上次唤醒偏差（ns）
        std::int64_t  exec_max  = 0;   // 最大执行时间（ns）
        std::int64_t  exec_last = 0;   // 上次执行时间（ns）
        std::uint64_t overruns  = 0;   // exec > deadline 次数
        std::int64_t  last_tick_ns = 0;

        // 唤醒偏差直方图：bucket i 覆盖 [2^(i-1), 2^i) ns，bucket 0 为 < 1ns
        std::array<std::uint64_t, HISTOGRAM_BINS> wake_hist{};

        // 返回第 percentile 百分位的上界（ns）；没有样本时返回 0
        [[nodiscard]] std::uint64_t wake_percentile(double percentile) const noexcept;

        void print(FILE* f = stdout, const char* tag = "") const;
    };

    using Task = std::function<void()>;

    Cyclic_task(Config cfg, Task task);
    ~Cyclic_task();

    // 接受任意可调用对象，内部统一为 std::function
    template <typename F,
              typename = std::enable_if_t<
                  std::is_invocable_r_v<void, F&> &&
                  !std::is_same_v<std::decay_t<F>, Cyclic_task> &&
                  !std::is_same_v<std::decay_t<F>, Task>>>
    Cyclic_task(Config cfg, F&& f)
        : Cyclic_task(std::move(cfg), Task(std::forward<F>(f)))
    {
    }

    Cyclic_task(const Cyclic_task&)            = delete;
    Cyclic_task& operator=(const Cyclic_task&) = delete;
    Cyclic_task(Cyclic_task&&)                 = delete;
    Cyclic_task& operator=(Cyclic_task&&)      = delete;

    // 阻塞运行直到 stop() 或任务抛异常。不能在同一个对象上重复调用。
    void run();

    // 请求停止；run() 最坏延迟一个周期后返回
    void stop() noexcept;

    [[nodiscard]] bool stop_requested() const noexcept;

    // 从任意线程安全读取
    [[nodiscard]] Stats stats() const;

    [[nodiscard]] const Config& config() const noexcept;
    [[nodiscard]] const std::string& name() const noexcept;
    [[nodiscard]] std::chrono::nanoseconds period() const noexcept;

private:
    struct Impl;

    Config            config_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> ran_{false};
    std::unique_ptr<Impl> impl_;
};

}  // namespace exec
