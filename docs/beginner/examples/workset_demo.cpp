// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

// Workset 示例：同进程启动 supervisor + 客户端，注册 executor 并调度任务。
//
// 用法：workset_demo [topology.json]
// 拓扑里必须包含：
//   "workset": [{"name": "control", "tasks": ["plan", "act"]}]

#include "exec/initializer.h"

#include <chrono>
#include <cstdio>
#include <string>

int main(int argc, char** argv)
{
    const std::string config = argc > 1 ? argv[1] : "topology_workset.json";

    exec::Initializer_options options;
    options.mode = exec::Model::BOTH;   // 同进程起 supervisor + 客户端，省掉单独启动
    options.config_path = config;
    options.application = "workset-demo";
    options.client_name = "workset-demo";
    options.ha_enabled = false;         // demo 只要单实例，不参与主备选举

    if (!exec::initialize(options)) {
        std::fprintf(stderr, "initialize failed: %s\n", config.c_str());
        return 1;
    }

    auto executor = exec::acquire_workset_executor("control");
    if (!executor.locked()) {
        std::fprintf(stderr, "another executor holds this workset\n");
        return 1;
    }

    int plan_runs = 0;
    int act_runs = 0;
    if (!executor.register_task("plan", [&plan_runs] { ++plan_runs; }) ||
        !executor.register_task("act", [&act_runs] { ++act_runs; })) {
        std::fprintf(stderr, "register_task failed\n");
        return 1;
    }
    executor.freeze_tasks();

    auto plan = exec::acquire_task("control", "plan");
    auto act = exec::acquire_task("control", "act");
    if (!plan.valid() || !act.valid()) {
        std::fprintf(stderr, "acquire_task failed\n");
        return 1;
    }

    const auto timeout = std::chrono::milliseconds{100};
    for (int i = 0; i < 3; ++i) {
        const auto result = plan.schedule();
        if (!result.accepted && !result.already) {
            std::fprintf(stderr, "schedule plan rejected\n");
            return 1;
        }
        (void)executor.poll_wait(timeout);
    }

    // 同一 task 连续调度两次：第二次是 already，只执行一次
    const auto first = act.schedule();
    const auto second = act.schedule();
    std::printf("act: first accepted=%d already=%d, second accepted=%d already=%d\n",
                first.accepted, first.already, second.accepted, second.already);
    (void)executor.poll_wait(timeout);

    std::printf("plan_runs=%d act_runs=%d\n", plan_runs, act_runs);
    return (plan_runs == 3 && act_runs == 1) ? 0 : 1;
}
