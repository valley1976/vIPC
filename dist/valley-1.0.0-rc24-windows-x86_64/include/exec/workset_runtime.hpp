// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"

// Workset 运行时角色；共享区布局和唤醒实现全部隐藏在 .cpp。
// Workset 内置 auto-reset event，不再依赖 Notification。

#include "ipc/workset.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace exec {
namespace broker {
class Broker;
}

// 由 Broker 创建的调度句柄；隐藏 workset/wake/index。
class LIBVALLEY_EXEC_EXPORT Task
{
public:
    struct Schedule_result
    {
        bool accepted = false;
        bool already = false;
    };

    Task() = default;

    [[nodiscard]] bool valid() const noexcept;
    [[nodiscard]] const std::string& workset_name() const;
    [[nodiscard]] const std::string& task_name() const;
    [[nodiscard]] Schedule_result schedule() const;

private:
    friend class broker::Broker;

    struct Impl;
    explicit Task(std::shared_ptr<Impl> impl) noexcept;

    std::shared_ptr<Impl> impl_;
};

class Workset_executor;
class Workset_scheduler;

[[nodiscard]] LIBVALLEY_EXEC_EXPORT Workset_executor
acquire_workset_executor(const std::string& workset);

// 单线程使用；持有 Workset executor robust mutex。
class LIBVALLEY_EXEC_EXPORT Workset_executor
{
public:
    Workset_executor();
    ~Workset_executor();

    Workset_executor(const Workset_executor&)            = delete;
    Workset_executor& operator=(const Workset_executor&) = delete;
    Workset_executor(Workset_executor&&)                 = delete;
    Workset_executor& operator=(Workset_executor&&)      = delete;

    [[nodiscard]] bool locked() const noexcept;
    [[nodiscard]] bool register_task(std::size_t index,
                                     ipc::Workset::Task task);
    [[nodiscard]] bool register_task(const std::string& name,
                                     ipc::Workset::Task task);
    void freeze_tasks() noexcept;

    [[nodiscard]] int poll(
        std::size_t max_count = std::numeric_limits<std::size_t>::max());
    [[nodiscard]] int poll_wait(
        std::chrono::milliseconds timeout,
        std::size_t max_count = std::numeric_limits<std::size_t>::max());

private:
    friend LIBVALLEY_EXEC_EXPORT Workset_executor
    acquire_workset_executor(const std::string& workset);

    Workset_executor(ipc::Workset workset, std::uint64_t epoch,
                     std::vector<std::string> task_names);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace exec
