// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/robust_mutex.h"
#include "ipc/synchronized.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace ipc {

template<typename T>
class Seqlock_writer;

// 读多写少共享状态；单 writer 由 Seqlock_writer 独占。
// reader 不持有 writer slot，只通过 sequence 重试。
template<typename T>
class Seqlock
{
    static_assert(std::is_trivially_copyable<T>::value,
                  "Seqlock<T> requires trivially copyable T");
    static_assert(std::is_trivially_destructible<T>::value,
                  "Seqlock<T> requires trivially destructible T");
    static_assert(std::is_default_constructible<T>::value,
                  "Seqlock<T> requires default constructible T");

public:
    static constexpr std::size_t ALIGNMENT = 64;
    static constexpr std::size_t MUTEX_OFFSET = 64;

    Seqlock(const Seqlock&) = delete;
    Seqlock& operator=(const Seqlock&) = delete;

    Seqlock(Seqlock&& orig) noexcept
        : header_{orig.header_}
        , value_{orig.value_}
    {
        orig.header_ = nullptr;
        orig.value_ = nullptr;
    }

    Seqlock& operator=(Seqlock&& orig) noexcept
    {
        if (this != &orig) {
            header_ = orig.header_;
            value_ = orig.value_;
            orig.header_ = nullptr;
            orig.value_ = nullptr;
        }
        return *this;
    }

    [[nodiscard]] static constexpr std::size_t required_size() noexcept
    {
        return DATA_OFFSET + sizeof(T);
    }

    [[nodiscard]] static constexpr std::size_t required_alignment() noexcept
    {
        return ALIGNMENT;
    }

    template<typename View>
    [[nodiscard]] static std::unique_ptr<Seqlock_writer<T>>
    create(const View& view, const std::string& mutex_name, T initial)
    {
        validate(view);
        auto* header = new (view.data) Header{};
        header->magic = MAGIC;
        header->version = VERSION;
        header->object_size = sizeof(T);
        auto* mutex = new (static_cast<std::byte*>(view.data) + MUTEX_OFFSET)
            Robust_mutex(mutex_name);
        auto* value = new (static_cast<std::byte*>(view.data) + DATA_OFFSET)
            T(std::move(initial));
        if (mutex->lock() == Robust_mutex::Lock_state::BUSY) {
            throw std::runtime_error{"Seqlock::create: writer lock busy"};
        }
        return std::unique_ptr<Seqlock_writer<T>>(
            new Seqlock_writer<T>(Seqlock{header, value}, mutex));
    }

    template<typename View>
    [[nodiscard]] static std::unique_ptr<Seqlock_writer<T>>
    acquire_writer(const View& view, const std::string& mutex_name)
    {
        auto seq = open(view);
        auto* mutex = reinterpret_cast<Robust_mutex*>(
            static_cast<std::byte*>(view.data) + MUTEX_OFFSET);
        (void)mutex_name;
        if (mutex->lock() == Robust_mutex::Lock_state::BUSY)
            return nullptr;
        return std::unique_ptr<Seqlock_writer<T>>(
            new Seqlock_writer<T>(std::move(seq), mutex));
    }

    template<typename View>
    [[nodiscard]] static Seqlock open(const View& view)
    {
        validate(view);
        auto* header = static_cast<Header*>(view.data);
        if (header->magic != MAGIC || header->version != VERSION ||
            header->object_size != sizeof(T))
            throw std::runtime_error{"Seqlock::open: layout mismatch"};
        auto* value = reinterpret_cast<T*>(
            static_cast<std::byte*>(view.data) + DATA_OFFSET);
        return Seqlock{header, value};
    }

    [[nodiscard]] bool valid() const noexcept
    {
        return header_ != nullptr && value_ != nullptr;
    }

    // reader 回调只看到稳定快照，不持有共享引用。
    template<typename Fn>
    bool try_apply_read(Fn&& fn, unsigned max_attempts = 16) const
    {
        if (!valid())
            return false;
        T snapshot;
        for (unsigned attempt = 0; attempt < max_attempts; ++attempt) {
            const std::uint64_t first =
                header_->sequence.load(std::memory_order_acquire);
            if ((first & 1U) != 0)
                continue;
            std::memcpy(&snapshot, value_, sizeof(T));
            std::atomic_thread_fence(std::memory_order_acquire);
            const std::uint64_t second =
                header_->sequence.load(std::memory_order_acquire);
            if (first == second && (second & 1U) == 0) {
                std::forward<Fn>(fn)(static_cast<const T&>(snapshot));
                return true;
            }
        }
        return false;
    }

    template<typename Fn>
    void apply_read(Fn&& fn) const
    {
        if (!try_apply_read(std::forward<Fn>(fn), 1024))
            throw std::runtime_error{"Seqlock::apply_read: writer is stuck"};
    }

private:
    friend class Seqlock_writer<T>;

    template<typename Fn>
    void apply_write_unlocked(Fn&& fn)
    {
        header_->sequence.fetch_add(1, std::memory_order_release);
        std::atomic_thread_fence(std::memory_order_release);
        try {
            std::forward<Fn>(fn)(*value_);
        } catch (...) {
            header_->sequence.fetch_add(1, std::memory_order_release);
            throw;
        }
        header_->sequence.fetch_add(1, std::memory_order_release);
    }

    static constexpr std::uint64_t MAGIC = 0x5345514C4F434B31ULL;
    static constexpr std::uint32_t VERSION = 1;

    struct alignas(ALIGNMENT) Header
    {
        std::uint64_t magic = 0;
        std::uint32_t version = 0;
        std::uint32_t object_size = 0;
        std::atomic<std::uint64_t> sequence{0};
        alignas(ALIGNMENT) unsigned char mutex_storage[sizeof(Robust_mutex)]{};
    };

    static constexpr std::size_t DATA_OFFSET =
        ((sizeof(Header) + ALIGNMENT - 1) / ALIGNMENT) * ALIGNMENT;

    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "Seqlock requires lock-free 64-bit atomics");

    template<typename View>
    static void validate(const View& view)
    {
        if (view.data == nullptr || view.size < required_size())
            throw std::invalid_argument{"Seqlock: region is too small"};
        if (reinterpret_cast<std::uintptr_t>(view.data) %
                required_alignment() !=
            0)
            throw std::invalid_argument{"Seqlock: region is misaligned"};
        if (alignof(T) > ALIGNMENT)
            throw std::invalid_argument{"Seqlock: T alignment too large"};
    }

    Seqlock(Header* header, T* value) noexcept
        : header_{header}
        , value_{value}
    {
    }

    Header* header_ = nullptr;
    T* value_ = nullptr;
};

// 独占 writer slot；析构释放 slot。
template<typename T>
class Seqlock_writer
{
public:
    Seqlock_writer(const Seqlock_writer&) = delete;
    Seqlock_writer& operator=(const Seqlock_writer&) = delete;

    ~Seqlock_writer()
    {
        if (mutex_ != nullptr)
            mutex_->unlock();
    }

    [[nodiscard]] bool valid() const noexcept
    {
        return mutex_ != nullptr && view_.valid();
    }

    template<typename Fn>
    void apply_write(Fn&& fn)
    {
        if (!valid())
            throw std::runtime_error{"Seqlock_writer::apply_write: not open"};
        view_.apply_write_unlocked(std::forward<Fn>(fn));
    }

private:
    friend class Seqlock<T>;

    Seqlock_writer(Seqlock<T> view, Robust_mutex* mutex) noexcept
        : view_{std::move(view)}
        , mutex_{mutex}
    {
    }

    Seqlock<T> view_;
    Robust_mutex* mutex_ = nullptr;
};

}  // namespace ipc
