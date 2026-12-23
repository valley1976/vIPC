// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/config.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>

namespace exec {

constexpr std::uint64_t BROKER_REGISTRY_MAGIC = 0x42524B5245473031ULL;
constexpr std::uint32_t BROKER_REGISTRY_VERSION = 1;
constexpr std::size_t BROKER_PROCESS_NAME_SIZE = 32;

struct Broker_process_slot
{
    char name[BROKER_PROCESS_NAME_SIZE]{};
    std::atomic<std::uint32_t> state{0};   // 0 free, 1 alive, 2 reserved
    std::atomic<std::uint32_t> role{0};    // 0 worker, 1 monitor
    std::atomic<std::uint32_t> pid{0};
    std::atomic<std::uint32_t> reserved{0};
    std::atomic<std::uint64_t> started_ns{0};
};

struct Broker_registry_region
{
    std::uint64_t magic = 0;
    std::uint32_t version = 0;
    std::uint32_t broker_count = 0;
    std::uint64_t epoch = 0;
};

static_assert(sizeof(Broker_registry_region) % alignof(Broker_process_slot) == 0,
              "broker slot array must be aligned");

class Broker_registry
{
public:
    [[nodiscard]] static constexpr std::size_t
    required_size(std::size_t broker_count =
                      DEFAULT_MAX_BROKER_PROCESSES) noexcept
    {
        if (broker_count == 0 ||
            broker_count > MAX_BROKER_PROCESSES_LIMIT)
            return 0;
        return sizeof(Broker_registry_region) +
               broker_count * sizeof(Broker_process_slot);
    }

    template <typename View>
    [[nodiscard]] static Broker_registry* create(
        const View& view, std::uint64_t epoch,
        std::size_t broker_count = DEFAULT_MAX_BROKER_PROCESSES)
    {
        const std::size_t bytes = required_size(broker_count);
        if (view.data == nullptr || bytes == 0 || view.size < bytes)
            return nullptr;
        auto* region = new (view.data) Broker_registry_region{};
        region->magic = BROKER_REGISTRY_MAGIC;
        region->version = BROKER_REGISTRY_VERSION;
        region->broker_count = static_cast<std::uint32_t>(broker_count);
        region->epoch = epoch;
        auto* slots = slots_of(region);
        for (std::size_t i = 0; i < broker_count; ++i)
            new (&slots[i]) Broker_process_slot{};
        return reinterpret_cast<Broker_registry*>(region);
    }

    template <typename View>
    [[nodiscard]] static Broker_registry* open(const View& view)
    {
        if (view.data == nullptr ||
            view.size < sizeof(Broker_registry_region))
            return nullptr;
        auto* region = static_cast<Broker_registry_region*>(view.data);
        if (region->magic != BROKER_REGISTRY_MAGIC ||
            region->version != BROKER_REGISTRY_VERSION ||
            region->broker_count == 0 ||
            region->broker_count > MAX_BROKER_PROCESSES_LIMIT ||
            view.size < required_size(region->broker_count))
            return nullptr;
        return reinterpret_cast<Broker_registry*>(region);
    }

    [[nodiscard]] Broker_registry_region* region() noexcept
    {
        return reinterpret_cast<Broker_registry_region*>(this);
    }

    [[nodiscard]] const Broker_registry_region* region() const noexcept
    {
        return reinterpret_cast<const Broker_registry_region*>(this);
    }

    [[nodiscard]] std::size_t count() const noexcept
    {
        return region()->broker_count;
    }

    [[nodiscard]] Broker_process_slot* slots() noexcept
    {
        return slots_of(region());
    }

    [[nodiscard]] const Broker_process_slot* slots() const noexcept
    {
        return slots_of(region());
    }

    using Alive_fn = bool (*)(std::uint32_t) noexcept;

    [[nodiscard]] bool reserve(const std::string& name) noexcept
    {
        auto* all = slots();
        const std::size_t slot_count = count();
        for (std::size_t i = 0; i < slot_count; ++i) {
            auto& slot = all[i];
            if (slot.state.load(std::memory_order_acquire) == 0 &&
                name == slot.name)
                return true;
        }
        for (std::size_t i = 0; i < slot_count; ++i) {
            auto& slot = all[i];
            if (slot.state.load(std::memory_order_acquire) != 0 ||
                slot.name[0] != '\0')
                continue;
            std::uint32_t expected = 0;
            if (!slot.state.compare_exchange_strong(
                    expected, 2, std::memory_order_acq_rel))
                continue;
            const std::size_t length =
                std::min(name.size(), BROKER_PROCESS_NAME_SIZE - 1);
            std::memcpy(slot.name, name.data(), length);
            slot.name[length] = '\0';
            slot.state.store(0, std::memory_order_release);
            return true;
        }
        return false;
    }

    [[nodiscard]] Broker_process_slot* claim(const std::string& name,
                                              std::uint32_t role,
                                              std::uint32_t pid,
                                              std::uint64_t now_ns,
                                              Alive_fn alive = nullptr) noexcept
    {
        auto* all = slots();
        const std::size_t slot_count = count();
        Broker_process_slot* target = nullptr;
        for (std::size_t i = 0; i < slot_count; ++i) {
            auto& slot = all[i];
            if (name != slot.name)
                continue;
            std::uint32_t expected =
                slot.state.load(std::memory_order_acquire);
            if (expected == 1) {
                const std::uint32_t owner =
                    slot.pid.load(std::memory_order_acquire);
                if (owner != pid && (alive == nullptr || alive(owner)))
                    return nullptr;
            }
            if (slot.state.compare_exchange_strong(
                    expected, 1, std::memory_order_acq_rel)) {
                target = &slot;
                break;
            }
        }
        if (target == nullptr) {
            target = claim_reusable_slot(all, slot_count, alive);
        }
        if (target == nullptr) {
            for (std::size_t i = 0; i < slot_count; ++i) {
                auto& slot = all[i];
                if (slot.state.load(std::memory_order_acquire) != 0 ||
                    slot.name[0] != '\0')
                    continue;
                std::uint32_t expected = 0;
                if (!slot.state.compare_exchange_strong(
                        expected, 1, std::memory_order_acq_rel))
                    continue;
                target = &slot;
                break;
            }
        }
        if (target == nullptr)
            return nullptr;
        const std::size_t length =
            std::min(name.size(), BROKER_PROCESS_NAME_SIZE - 1);
        std::memcpy(target->name, name.data(), length);
        target->name[length] = '\0';
        target->role.store(role, std::memory_order_release);
        target->pid.store(pid, std::memory_order_release);
        target->started_ns.store(now_ns, std::memory_order_release);
        return target;
    }

    void release(const std::string& name, std::uint32_t pid) noexcept
    {
        auto* all = slots();
        const std::size_t slot_count = count();
        for (std::size_t i = 0; i < slot_count; ++i) {
            auto& slot = all[i];
            if (name != slot.name)
                continue;
            if (slot.pid.load(std::memory_order_acquire) != pid)
                continue;
            slot.pid.store(0, std::memory_order_release);
            slot.name[0] = '\0';
            slot.state.store(0, std::memory_order_release);
        }
    }

private:
    static Broker_process_slot* claim_reusable_slot(
        Broker_process_slot* all, std::size_t slot_count,
        Alive_fn alive) noexcept
    {
        for (std::size_t i = 0; i < slot_count; ++i) {
            auto& slot = all[i];
            std::uint32_t expected =
                slot.state.load(std::memory_order_acquire);
            if (expected == 1) {
                const std::uint32_t owner =
                    slot.pid.load(std::memory_order_acquire);
                if (alive == nullptr || alive(owner))
                    continue;
                if (!slot.state.compare_exchange_strong(
                        expected, 0, std::memory_order_acq_rel))
                    continue;
                slot.pid.store(0, std::memory_order_release);
                slot.name[0] = '\0';
            } else if (expected == 0 && slot.name[0] == '\0') {
                if (!slot.state.compare_exchange_strong(
                        expected, 1, std::memory_order_acq_rel))
                    continue;
                return &slot;
            }
        }
        return nullptr;
    }

    static Broker_process_slot* slots_of(Broker_registry_region* region) noexcept
    {
        return reinterpret_cast<Broker_process_slot*>(
            reinterpret_cast<std::byte*>(region) +
            sizeof(Broker_registry_region));
    }

    static const Broker_process_slot*
    slots_of(const Broker_registry_region* region) noexcept
    {
        return reinterpret_cast<const Broker_process_slot*>(
            reinterpret_cast<const std::byte*>(region) +
            sizeof(Broker_registry_region));
    }
};

}  // namespace exec
