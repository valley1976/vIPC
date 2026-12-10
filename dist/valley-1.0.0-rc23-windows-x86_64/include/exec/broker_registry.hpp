// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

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
constexpr std::size_t MAX_BROKER_PROCESSES = 16;
constexpr std::size_t BROKER_PROCESS_NAME_SIZE = 32;

struct Broker_process_slot
{
    char name[BROKER_PROCESS_NAME_SIZE]{};
    std::atomic<std::uint32_t> state{0};   // 0 free, 1 alive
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
    Broker_process_slot slots[MAX_BROKER_PROCESSES]{};
};

class Broker_registry
{
public:
    [[nodiscard]] static constexpr std::size_t required_size() noexcept
    {
        return sizeof(Broker_registry_region);
    }

    template <typename View>
    [[nodiscard]] static Broker_registry* create(const View& view,
                                                  std::uint64_t epoch)
    {
        if (view.data == nullptr ||
            view.size < sizeof(Broker_registry_region))
            return nullptr;
        auto* region = new (view.data) Broker_registry_region{};
        region->magic = BROKER_REGISTRY_MAGIC;
        region->version = BROKER_REGISTRY_VERSION;
        region->broker_count = static_cast<std::uint32_t>(
            MAX_BROKER_PROCESSES);
        region->epoch = epoch;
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
            region->version != BROKER_REGISTRY_VERSION)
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

    [[nodiscard]] Broker_process_slot* slots() noexcept
    {
        return region()->slots;
    }

    [[nodiscard]] const Broker_process_slot* slots() const noexcept
    {
        return region()->slots;
    }

    using Alive_fn = bool (*)(std::uint32_t) noexcept;

    [[nodiscard]] bool reserve(const std::string& name) noexcept
    {
        for (const auto& slot : region()->slots) {
            if (slot.state.load(std::memory_order_acquire) == 0 &&
                name == slot.name)
                return true;
        }
        for (auto& slot : region()->slots) {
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
        Broker_process_slot* target = nullptr;
        for (auto& slot : region()->slots) {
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
            for (auto& slot : region()->slots) {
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
                    target = &slot;
                    break;
                }
            }
        }
        if (target == nullptr) {
            for (auto& slot : region()->slots) {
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
        for (auto& slot : region()->slots) {
            if (name != slot.name)
                continue;
            if (slot.pid.load(std::memory_order_acquire) != pid)
                continue;
            slot.pid.store(0, std::memory_order_release);
            slot.name[0] = '\0';
            slot.state.store(0, std::memory_order_release);
        }
    }
};

}  // namespace exec
