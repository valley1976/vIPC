// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

// Cyclic_task 示例：严格周期运行 10ms 任务，200ms 后停止并打印统计。
// 用法：cyclic_task_demo

#include "exec/cyclic_task.hpp"

#include <chrono>
#include <cstdio>
#include <thread>

int main()
{
    int tick_count = 0;

    exec::Cyclic_task::Config config;
    config.period = std::chrono::milliseconds{10};
    config.name = "demo-10ms";

    exec::Cyclic_task task(config, [&tick_count] { ++tick_count; });

    // run() 阻塞，stop() 从别的线程调用；最坏延迟一个周期返回
    std::thread runner([&task] { task.run(); });
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    task.stop();
    runner.join();

    const auto stats = task.stats();
    std::printf("ticks=%llu misses=%llu wake_max=%lld ns exec_max=%lld ns\n",
                static_cast<unsigned long long>(stats.ticks),
                static_cast<unsigned long long>(stats.misses),
                static_cast<long long>(stats.wake_max),
                static_cast<long long>(stats.exec_max));
    stats.print(stdout, "demo");

    return (stats.ticks > 0 && tick_count > 0) ? 0 : 1;
}
