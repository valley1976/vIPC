// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

// rc18 shared 接口示例：Synchronized<T> 的 create/acquire + Seqlock<T> 的 writer/reader。
// 用 Model::BOTH 在同一进程里起 supervisor + 客户端，不需要另开进程。
//
// 用法：shared_region_demo [topology_shared.json]

#include "exec/initializer.h"

#include <cstdint>
#include <cstdio>
#include <exception>
#include <string>

namespace {

struct Params
{
    std::uint64_t mode = 0;
    double gain = 1.0;
};

struct Pose
{
    double x = 0.0;
    double y = 0.0;
};

}  // namespace

int main(int argc, char** argv)
{
    const std::string config = argc > 1 ? argv[1] : "topology_shared.json";

    exec::Initializer_options options;
    options.mode = exec::Model::BOTH;
    options.config_path = config;
    options.application = "shared-demo";
    options.client_name = "shared-demo";
    options.ha_enabled = false;

    if (!exec::initialize(options)) {
        std::fprintf(stderr, "initialize failed: %s\n", config.c_str());
        return 1;
    }

    // shared 区域随 Attach_response 下发，所以先 attach 一个 topic
    auto subscriber = exec::acquire_subscriber("/demo/imu", "shared-client");
    if (!subscriber) {
        std::fprintf(stderr, "attach demo topic failed\n");
        return 1;
    }

    try {
        // 1) Synchronized<T>：第一个进程 create，随后 acquire 打开
        auto params = exec::create_shared<Params>("param", Params{});
        params.apply([](Params& value) {
            value.mode = 2;
            value.gain = 0.5;
        });

        auto reopened = exec::acquire_shared<Params>("param");
        const auto mode =
            reopened.apply([](const Params& value) { return value.mode; });

        // 2) Seqlock<T>：writer 独占写，reader 无锁读快照
        auto writer = exec::create_seqlock<Pose>("pose", Pose{});
        writer->apply_write([](Pose& pose) {
            pose.x = 1.0;
            pose.y = 2.0;
        });

        auto pose = exec::acquire_seqlock<Pose>("pose");
        double x = 0.0;
        double y = 0.0;
        const bool read_ok = pose.try_apply_read([&x, &y](const Pose& value) {
            x = value.x;
            y = value.y;
        });

        std::printf("mode=%llu pose=(%.1f, %.1f) read_ok=%d\n",
                    static_cast<unsigned long long>(mode), x, y,
                    read_ok ? 1 : 0);

        const bool ok = mode == 2 && read_ok && x == 1.0 && y == 2.0;
        return ok ? 0 : 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "shared demo failed: %s\n", error.what());
        return 1;
    }
}
