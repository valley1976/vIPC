// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "data/export.h"
#include "data/recorder.h"

namespace serve {
class Event_loop;
}

namespace data {

struct Recorder_control_status
{
    std::string name;
    bool running = false;
    bool failed = false;
    std::string error;
    std::vector<Bundle_metrics> metrics;
};

// 录制宿主暴露的本地控制面；handler 在 serve loop 线程执行。
class LIBVALLEY_DATA_EXPORT Recorder_control_server
{
public:
    struct Options
    {
        std::string address;
    };

    struct Handlers
    {
        std::function<std::vector<Recorder_control_status>()> list;
        std::function<bool(const std::string& name, std::string& error)> start;
        std::function<bool(const std::string& name, std::string& error)> stop;
    };

    explicit Recorder_control_server(Options options, Handlers handlers = {});
    ~Recorder_control_server();

    Recorder_control_server(const Recorder_control_server&) = delete;
    Recorder_control_server& operator=(const Recorder_control_server&) = delete;

    [[nodiscard]] bool start();
    [[nodiscard]] bool start(serve::Event_loop& loop);
    void stop();

    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::string address() const;
    [[nodiscard]] std::string error() const;
    void set_handlers(Handlers handlers);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

class LIBVALLEY_DATA_EXPORT Recorder_control_client
{
public:
    struct Options
    {
        std::string address;
        std::chrono::milliseconds connect_timeout{2000};
        std::chrono::milliseconds request_timeout{2000};
    };

    explicit Recorder_control_client(Options options);
    ~Recorder_control_client();

    Recorder_control_client(const Recorder_control_client&) = delete;
    Recorder_control_client& operator=(const Recorder_control_client&) = delete;

    [[nodiscard]] bool connect();
    [[nodiscard]] bool list(std::vector<Recorder_control_status>& statuses,
                            std::string& error);
    [[nodiscard]] bool start(const std::string& name, std::string& error);
    [[nodiscard]] bool stop(const std::string& name, std::string& error);
    void close();

    [[nodiscard]] bool connected() const noexcept;
    [[nodiscard]] std::string address() const;
    [[nodiscard]] std::string error() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace data
