// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "data/export.h"
#include "data/trigger.h"

namespace serve {
class Event_loop;
}

namespace data {

// 跨进程/跨域 Trigger 接收端。
//
// 地址使用 serve 的统一格式：
//   ipc://name                 同机跨进程（UDS / named pipe）
//   tcp://host:port            跨域（可信网络）
//
// 协议是 serve RPC；请求 payload 是 Trigger::to_string() 的 JSON，
// 成功响应 "ok"，拒绝响应 "rejected"。
class LIBVALLEY_DATA_EXPORT Trigger_sink
{
public:
    static constexpr std::uint16_t SUBMIT_METHOD = 1;
    static constexpr std::size_t MAX_TRIGGER_BYTES = 64 * 1024;

    struct Options
    {
        // 必填；支持 ipc:// 和 tcp://。
        std::string address;
    };

    // 在 serve event loop 线程调用；返回 false 表示拒绝该 Trigger。
    // handler 不应阻塞；需要耗时处理时应先入本地队列。
    using Handler = std::function<bool(Trigger::Ptr)>;

    explicit Trigger_sink(Options options, Handler handler = {});
    ~Trigger_sink();

    Trigger_sink(const Trigger_sink&) = delete;
    Trigger_sink& operator=(const Trigger_sink&) = delete;

    [[nodiscard]] bool start();
    // 使用调用方已有的 serve event loop；sink 不 start/stop 该 loop。
    // loop 必须比 sink 活得久。
    [[nodiscard]] bool start(serve::Event_loop& loop);
    void stop();

    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] std::string address() const;
    [[nodiscard]] std::string error() const;

    [[nodiscard]] std::uint64_t accepted() const noexcept;
    [[nodiscard]] std::uint64_t rejected() const noexcept;
    [[nodiscard]] std::uint64_t parse_errors() const noexcept;

    void set_handler(Handler handler);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

// 发送端；与 Trigger_sink 配对，支持同一套地址格式。
class LIBVALLEY_DATA_EXPORT Trigger_client
{
public:
    struct Options
    {
        std::string address;
        std::chrono::milliseconds connect_timeout{2000};
        std::chrono::milliseconds request_timeout{2000};
    };

    explicit Trigger_client(Options options);
    ~Trigger_client();

    Trigger_client(const Trigger_client&) = delete;
    Trigger_client& operator=(const Trigger_client&) = delete;

    [[nodiscard]] bool connect();
    [[nodiscard]] bool send(const Trigger& trigger);
    void close();

    [[nodiscard]] bool connected() const noexcept;
    [[nodiscard]] std::string address() const;
    [[nodiscard]] std::string error() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace data
