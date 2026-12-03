// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"
#include "ipc/channel.h"

#include <memory>
#include <string>
#include <vector>

namespace ipc {
class Channel; 
class Notification;
class Event;
}

namespace exec {

enum class Model {
    BROKER,
    SUPERVISOR,
    BOTH
};

struct Initializer_options {
    Model mode = Model::BROKER;
    // supervisor 配置路径；SUPERVISOR/BOTH 必填。
    std::string config_path;
    // Broker/Supervisor 共用 application 名。
    std::string application;
    std::string socket_dir = "/tmp";
    std::string client_name = "valley";
    bool monitor = false;
    bool ha_enabled = true;
    bool takeover = false;
};


// 创建并启动 Broker/Supervisor；不进入阻塞循环。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT bool initialize(
    const Initializer_options& options);

// 获取已 attach 的 Channel/Notification；调用前必须先 initialize()。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<ipc::Channel>
acquire_channel(const std::string& group, const std::string& topic);
[[nodiscard]] LIBVALLEY_EXEC_EXPORT std::shared_ptr<ipc::Notification>
acquire_notification(const std::string& name);


}  // namespace exec
