// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/config.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

namespace exec {

constexpr std::uint64_t PERIODIC_METRICS_MAGIC = 0x504552494F444D31ULL;
constexpr std::uint32_t PERIODIC_METRICS_VERSION = 3;
constexpr std::size_t PERIODIC_NAME_SIZE = 64;
constexpr std::size_t PERIODIC_BROKER_SIZE = 32;
constexpr std::size_t PERIODIC_PRIORITY_SIZE = 16;

struct Periodic_task_slot
{
    char broker[PERIODIC_BROKER_SIZE]{};
    char name[PERIODIC_NAME_SIZE]{};
    char priority[PERIODIC_PRIORITY_SIZE]{};
    std::int32_t affinity = -1;
    std::uint64_t period_ns = 0;
    std::uint64_t deadline_ns = 0;
    std::atomic<std::uint32_t> owner_pid{0};
    std::atomic<std::uint32_t> state{0};   // 0 free, 1 running, 2 stopped

    std::atomic<std::uint64_t> sequence{0};
    std::atomic<std::uint64_t> ticks{0};
    std::atomic<std::uint64_t> misses{0};
    std::atomic<std::uint64_t> overruns{0};
    std::atomic<std::int64_t> last_tick_ns{0};
    std::atomic<std::int64_t> wake_last_ns{0};
    std::atomic<std::int64_t> wake_max_ns{0};
    std::atomic<std::int64_t> exec_last_ns{0};
    std::atomic<std::int64_t> exec_max_ns{0};
};

struct Periodic_metrics_header
{
    std::uint64_t magic = 0;
    std::uint32_t version = 0;
    std::uint32_t task_count = 0;
    std::uint64_t pid = 0;
    std::uint64_t created_ns = 0;
    std::uint64_t epoch = 0;
};

struct Periodic_task_snapshot
{
    std::string broker;
    std::string name;
    std::string priority;
    std::int32_t affinity = -1;
    std::uint64_t period_ns = 0;
    std::uint64_t deadline_ns = 0;
    std::uint64_t ticks = 0;
    std::uint64_t misses = 0;
    std::uint64_t overruns = 0;
    std::int64_t last_tick_ns = 0;
    std::int64_t wake_last_ns = 0;
    std::int64_t wake_max_ns = 0;
    std::int64_t exec_last_ns = 0;
    std::int64_t exec_max_ns = 0;
    std::uint32_t state = 0;
};

class Periodic_metrics
{
public:
    [[nodiscard]] static constexpr std::size_t
    required_size(std::size_t task_count =
                      DEFAULT_MAX_PERIODIC_TASKS) noexcept
    {
        if (task_count == 0 ||
            task_count > MAX_PERIODIC_TASKS_LIMIT)
            return 0;
        return sizeof(Periodic_metrics_header) +
               task_count * sizeof(Periodic_task_slot);
    }

    template<typename View>
    [[nodiscard]] static Periodic_metrics* create(
        const View& view, std::uint64_t pid, std::uint64_t now_ns,
        std::uint64_t epoch = 0,
        std::size_t task_count = DEFAULT_MAX_PERIODIC_TASKS)
    {
        const std::size_t bytes = required_size(task_count);
        if (view.data == nullptr || bytes == 0 || view.size < bytes)
            return nullptr;
        auto* header = new (view.data) Periodic_metrics_header{};
        header->magic = PERIODIC_METRICS_MAGIC;
        header->version = PERIODIC_METRICS_VERSION;
        header->task_count = static_cast<std::uint32_t>(task_count);
        header->pid = pid;
        header->created_ns = now_ns;
        header->epoch = epoch;
        auto* slots = slots_of(header);
        for (std::size_t i = 0; i < task_count; ++i)
            new (&slots[i]) Periodic_task_slot{};
        return reinterpret_cast<Periodic_metrics*>(header);
    }

    template<typename View>
    [[nodiscard]] static Periodic_metrics* open(const View& view)
    {
        if (view.data == nullptr ||
            view.size < sizeof(Periodic_metrics_header))
            return nullptr;
        auto* header = static_cast<Periodic_metrics_header*>(view.data);
        if (header->magic != PERIODIC_METRICS_MAGIC ||
            header->version != PERIODIC_METRICS_VERSION ||
            header->task_count == 0 ||
            header->task_count > MAX_PERIODIC_TASKS_LIMIT ||
            view.size < required_size(header->task_count))
            return nullptr;
        return reinterpret_cast<Periodic_metrics*>(header);
    }

    [[nodiscard]] Periodic_metrics_header* header() noexcept
    {
        return reinterpret_cast<Periodic_metrics_header*>(this);
    }

    [[nodiscard]] const Periodic_metrics_header* header() const noexcept
    {
        return reinterpret_cast<const Periodic_metrics_header*>(this);
    }

    [[nodiscard]] std::size_t count() const noexcept
    {
        return header()->task_count;
    }

    [[nodiscard]] Periodic_task_slot* slots() noexcept
    {
        return slots_of(header());
    }

    [[nodiscard]] const Periodic_task_slot* slots() const noexcept
    {
        return slots_of(header());
    }

    static void reset_slot(Periodic_task_slot& slot) noexcept
    {
        slot.sequence.store(0, std::memory_order_relaxed);
        slot.ticks.store(0, std::memory_order_relaxed);
        slot.misses.store(0, std::memory_order_relaxed);
        slot.overruns.store(0, std::memory_order_relaxed);
        slot.last_tick_ns.store(0, std::memory_order_relaxed);
        slot.wake_last_ns.store(0, std::memory_order_relaxed);
        slot.wake_max_ns.store(0, std::memory_order_relaxed);
        slot.exec_last_ns.store(0, std::memory_order_relaxed);
        slot.exec_max_ns.store(0, std::memory_order_relaxed);
    }

    [[nodiscard]] bool reserve(const std::string& broker,
                               const std::string& name,
                               const std::string& priority = {},
                               std::int32_t affinity = -1) noexcept
    {
        auto* all = slots();
        for (std::size_t i = 0; i < count(); ++i) {
            std::uint32_t expected = 0;
            if (!all[i].state.compare_exchange_strong(
                    expected, 1, std::memory_order_acq_rel))
                continue;
            reset_slot(all[i]);
            const std::size_t broker_length =
                std::min(broker.size(), PERIODIC_BROKER_SIZE - 1);
            std::memcpy(all[i].broker, broker.data(), broker_length);
            all[i].broker[broker_length] = '\0';
            const std::size_t length =
                std::min(name.size(), PERIODIC_NAME_SIZE - 1);
            std::memcpy(all[i].name, name.data(), length);
            all[i].name[length] = '\0';
            const std::size_t priority_length =
                std::min(priority.size(), PERIODIC_PRIORITY_SIZE - 1);
            std::memcpy(all[i].priority, priority.data(), priority_length);
            all[i].priority[priority_length] = '\0';
            all[i].affinity = affinity;
            all[i].state.store(0, std::memory_order_release);
            return true;
        }
        return false;
    }

    using Alive_fn = bool (*)(std::uint32_t) noexcept;

    [[nodiscard]] Periodic_task_slot* claim(const std::string& broker,
                                             const std::string& name,
                                             std::uint64_t period_ns,
                                             std::uint64_t deadline_ns,
                                             std::uint32_t pid,
                                             Alive_fn alive = nullptr) noexcept
    {
        auto* all = slots();
        for (std::size_t i = 0; i < count(); ++i) {
            if (all[i].state.load(std::memory_order_acquire) == 0)
                continue;
            if (name != all[i].name || broker != all[i].broker)
                continue;
            std::uint32_t reserved = 0;
            if (all[i].state.compare_exchange_strong(
                    reserved, 1, std::memory_order_acq_rel)) {
                char preserved_priority[PERIODIC_PRIORITY_SIZE]{};
                std::memcpy(preserved_priority, all[i].priority,
                            sizeof preserved_priority);
                const std::int32_t preserved_affinity = all[i].affinity;
                begin_slot_update(all[i]);
                const std::size_t broker_length =
                    std::min(broker.size(), PERIODIC_BROKER_SIZE - 1);
                std::memcpy(all[i].broker, broker.data(), broker_length);
                all[i].broker[broker_length] = '\0';
                const std::size_t length =
                    std::min(name.size(), PERIODIC_NAME_SIZE - 1);
                std::memcpy(all[i].name, name.data(), length);
                all[i].name[length] = '\0';
                std::memcpy(all[i].priority, preserved_priority,
                            sizeof preserved_priority);
                all[i].affinity = preserved_affinity;
                all[i].period_ns = period_ns;
                all[i].deadline_ns = deadline_ns;
                all[i].owner_pid.store(pid, std::memory_order_release);
                finish_slot_update(all[i]);
                return &all[i];
            }
            const std::uint32_t owner =
                all[i].owner_pid.load(std::memory_order_acquire);
            if (owner != pid && (alive == nullptr || alive(owner)))
                return nullptr;
            std::uint32_t expected =
                all[i].state.load(std::memory_order_acquire);
            if (!all[i].state.compare_exchange_strong(
                    expected, 0, std::memory_order_acq_rel))
                return nullptr;
            all[i].owner_pid.store(0, std::memory_order_release);
            all[i].name[0] = '\0';
        }
        return claim_free_slot(broker, name, period_ns, deadline_ns, pid,
                               alive);
    }

    [[nodiscard]] Periodic_task_slot* find(const std::string& name) noexcept
    {
        auto* all = slots();
        for (std::size_t i = 0; i < count(); ++i) {
            if (all[i].state.load(std::memory_order_acquire) == 0)
                continue;
            if (name == all[i].name)
                return &all[i];
        }
        return nullptr;
    }

private:
    Periodic_task_slot* claim_free_slot(
        const std::string& broker, const std::string& name,
        std::uint64_t period_ns, std::uint64_t deadline_ns,
        std::uint32_t pid, Alive_fn alive) noexcept
    {
        auto* all = slots();
        for (std::size_t i = 0; i < count(); ++i) {
            std::uint32_t expected = 0;
            if (!all[i].state.compare_exchange_strong(
                    expected, 1, std::memory_order_acq_rel)) {
                if (expected == 1 && alive != nullptr) {
                    const std::uint32_t owner =
                        all[i].owner_pid.load(std::memory_order_acquire);
                    if (owner != 0 && !alive(owner)) {
                        std::uint32_t stale = 1;
                        if (all[i].state.compare_exchange_strong(
                                stale, 0, std::memory_order_acq_rel)) {
                            all[i].owner_pid.store(0, std::memory_order_release);
                            all[i].name[0] = '\0';
                            expected = 0;
                            if (!all[i].state.compare_exchange_strong(
                                    expected, 1, std::memory_order_acq_rel))
                                continue;
                        } else {
                            continue;
                        }
                    } else {
                        continue;
                    }
                } else {
                    continue;
                }
            }
            begin_slot_update(all[i]);
            const std::size_t broker_length =
                std::min(broker.size(), PERIODIC_BROKER_SIZE - 1);
            std::memcpy(all[i].broker, broker.data(), broker_length);
            all[i].broker[broker_length] = '\0';
            const std::size_t length =
                std::min(name.size(), PERIODIC_NAME_SIZE - 1);
            std::memcpy(all[i].name, name.data(), length);
            all[i].name[length] = '\0';
            all[i].period_ns = period_ns;
            all[i].deadline_ns = deadline_ns;
            all[i].owner_pid.store(pid, std::memory_order_release);
            finish_slot_update(all[i]);
            return &all[i];
        }
        return nullptr;
    }

    static void begin_slot_update(Periodic_task_slot& slot) noexcept
    {
        reset_slot(slot);
        slot.sequence.store(1, std::memory_order_release);
    }

    static void finish_slot_update(Periodic_task_slot& slot) noexcept
    {
        slot.sequence.store(2, std::memory_order_release);
    }

    static Periodic_task_slot* slots_of(Periodic_metrics_header* header) noexcept
    {
        return reinterpret_cast<Periodic_task_slot*>(header + 1);
    }

    static const Periodic_task_slot*
    slots_of(const Periodic_metrics_header* header) noexcept
    {
        return reinterpret_cast<const Periodic_task_slot*>(header + 1);
    }
};

class Periodic_stats_writer
{
public:
    Periodic_stats_writer(Periodic_task_slot* slot,
                          std::shared_ptr<void> owner) noexcept
        : slot_{slot}
        , owner_{std::move(owner)}
    {
    }

    ~Periodic_stats_writer()
    {
        if (slot_ != nullptr)
            slot_->state.store(2, std::memory_order_release);
    }

    Periodic_stats_writer(const Periodic_stats_writer&) = delete;
    Periodic_stats_writer& operator=(const Periodic_stats_writer&) = delete;

    void set_running(bool running) noexcept
    {
        if (slot_ != nullptr)
            slot_->state.store(running ? 1 : 2,
                               std::memory_order_release);
    }

    void publish(std::uint64_t ticks, std::uint64_t misses,
                 std::uint64_t overruns, std::int64_t last_tick_ns,
                 std::int64_t wake_last_ns, std::int64_t wake_max_ns,
                 std::int64_t exec_last_ns, std::int64_t exec_max_ns) noexcept
    {
        if (slot_ == nullptr)
            return;
        const auto sequence = slot_->sequence.load(std::memory_order_relaxed);
        slot_->sequence.store(sequence + 1, std::memory_order_release);
        slot_->ticks.store(ticks, std::memory_order_relaxed);
        slot_->misses.store(misses, std::memory_order_relaxed);
        slot_->overruns.store(overruns, std::memory_order_relaxed);
        slot_->last_tick_ns.store(last_tick_ns, std::memory_order_relaxed);
        slot_->wake_last_ns.store(wake_last_ns, std::memory_order_relaxed);
        slot_->wake_max_ns.store(wake_max_ns, std::memory_order_relaxed);
        slot_->exec_last_ns.store(exec_last_ns, std::memory_order_relaxed);
        slot_->exec_max_ns.store(exec_max_ns, std::memory_order_relaxed);
        slot_->sequence.store(sequence + 2, std::memory_order_release);
    }

private:
    Periodic_task_slot* slot_ = nullptr;
    std::shared_ptr<void> owner_;
};

inline bool read_periodic_slot(const Periodic_task_slot& slot,
                               Periodic_task_snapshot& out) noexcept
{
    const auto first = slot.sequence.load(std::memory_order_acquire);
    if ((first & 1U) != 0)
        return false;
    std::size_t name_length = 0;
    while (name_length < PERIODIC_NAME_SIZE && slot.name[name_length] != '\0')
        ++name_length;
    std::size_t broker_length = 0;
    while (broker_length < PERIODIC_BROKER_SIZE &&
           slot.broker[broker_length] != '\0')
        ++broker_length;
    out.broker.assign(slot.broker, broker_length);
    out.name.assign(slot.name, name_length);
    std::size_t priority_length = 0;
    while (priority_length < PERIODIC_PRIORITY_SIZE &&
           slot.priority[priority_length] != '\0')
        ++priority_length;
    out.priority.assign(slot.priority, priority_length);
    out.affinity = slot.affinity;
    out.period_ns = slot.period_ns;
    out.deadline_ns = slot.deadline_ns;
    out.ticks = slot.ticks.load(std::memory_order_relaxed);
    out.misses = slot.misses.load(std::memory_order_relaxed);
    out.overruns = slot.overruns.load(std::memory_order_relaxed);
    out.last_tick_ns = slot.last_tick_ns.load(std::memory_order_relaxed);
    out.wake_last_ns = slot.wake_last_ns.load(std::memory_order_relaxed);
    out.wake_max_ns = slot.wake_max_ns.load(std::memory_order_relaxed);
    out.exec_last_ns = slot.exec_last_ns.load(std::memory_order_relaxed);
    out.exec_max_ns = slot.exec_max_ns.load(std::memory_order_relaxed);
    out.state = slot.state.load(std::memory_order_relaxed);
    const auto second = slot.sequence.load(std::memory_order_acquire);
    return first == second && (second & 1U) == 0;
}

}  // namespace exec
