// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

// Synchronized_pool 示例：在一块自管内存上建池、按名字取 Synchronized<T>、再重新附着。
// 只用安装包里的公开头；拓扑 shared 区域的跨进程访问不在公开 SDK 内。
// 用法：shared_pool_demo

#include "ipc/synchronized_pool.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

struct Counter
{
    std::uint64_t value = 0;
};

}  // namespace

int main()
{
    alignas(64) static std::byte storage[2048]{};

    const std::vector<ipc::Synchronized_spec> specs{
        ipc::make_synchronized_spec<Counter>("state")};

    if (ipc::Synchronized_pool::required_size(specs) > sizeof storage) {
        std::fprintf(stderr, "storage too small\n");
        return 1;
    }

    auto pool = ipc::Synchronized_pool::create(
        ipc::Region_view{storage, sizeof storage, "demo-pool"}, specs);
    if (!pool.valid()) {
        std::fprintf(stderr, "pool create failed\n");
        return 1;
    }

    auto state = pool.create<Counter>("state", {});
    state.apply([](Counter& counter) { counter.value = 42; });

    // 模拟另一个进程：open 同一块内存，再按名字取同一个槽位
    auto reopened = ipc::Synchronized_pool::open(
        ipc::Region_view{storage, sizeof storage, "demo-pool"});
    const auto value = reopened.open<Counter>("state").apply(
        [](const Counter& counter) { return counter.value; });

    std::printf("value=%llu\n", static_cast<unsigned long long>(value));
    return value == 42 ? 0 : 1;
}
