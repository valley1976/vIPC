// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "ipc/export.h"

#include <cstddef>
#include <string>

#if !defined(_WIN32)
#  include <pthread.h>
#endif

namespace ipc {

// 跨进程 robust mutex。
// POSIX 直接放在共享内存；Windows 只保存命名 mutex 的名字，
// 真正的 HANDLE 由每个进程在本地打开并缓存。
class LIBVALLEY_IPC_EXPORT Robust_mutex
{
public:
    enum class Lock_state
    {
        ACQUIRED,
        RECOVERED,
        // try_lock 失败时也会写入该值，调用方仍应先检查返回值。
        BUSY
    };

    explicit Robust_mutex(const std::string& name = {});
    ~Robust_mutex();

    Robust_mutex(const Robust_mutex&) = delete;
    Robust_mutex& operator=(const Robust_mutex&) = delete;
    Robust_mutex(Robust_mutex&&) = delete;
    Robust_mutex& operator=(Robust_mutex&&) = delete;

    [[nodiscard]] Lock_state lock();
    [[nodiscard]] bool try_lock(Lock_state& state);
    void unlock() noexcept;

    // 非拥有 view：指向已经创建在共享内存中的 Robust_mutex，不构造/不析构。
    // 仅用于 attach 侧；create 侧仍由 Robust_mutex 构造一次。
    class LIBVALLEY_IPC_EXPORT View
    {
    public:
        explicit View(Robust_mutex& mutex) noexcept : mutex_{&mutex} {}

        [[nodiscard]] Lock_state lock() { return mutex_->lock(); }
        [[nodiscard]] bool try_lock(Lock_state& state)
        {
            return mutex_->try_lock(state);
        }
        void unlock() noexcept { mutex_->unlock(); }

    private:
        Robust_mutex* mutex_;
    };

private:
#if defined(_WIN32)
    static constexpr std::size_t NAME_CAPACITY = 96;
    char name_[NAME_CAPACITY]{};
#else
    pthread_mutex_t mutex_{};
#endif
};

}  // namespace ipc
