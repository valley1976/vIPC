// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

// 公开的回调类型别名：门面（serve::Server / serve::Client）只暴露这几个，
// 内部 rpc 层用同一组类型，所以实现细节头文件可以留在 src/ 下。

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

#include "serve/message.h"
#include "serve/session_base.h"
#include "serve/status.h"

namespace serve {

// 方法/通知处理器：request 阶段可直接读 message，response 由调用方回填
using Method_handler = std::function<void(const Session_base::Ptr& session,
                                          const Message& request, Message& response)>;

using Notification_handler = std::function<void(
    const Session_base::Ptr& session, const Message& request)>;

// 请求完成回调：status 见 rpc::Status
using Response_handler = std::function<void(Message response)>;

using Broadcast_handler =
    std::function<void(std::uint64_t session_id, Message response)>;

}  // namespace serve
