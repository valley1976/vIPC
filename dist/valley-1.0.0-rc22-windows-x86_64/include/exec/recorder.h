// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

// exec 侧的录制适配：把公开的 exec::Subscriber 加到 data::Recorder 上，
// 使 SDK 用户不必接触 ipc::Channel / ipc::Subscriber。

#include "exec/export.h"
#include "exec/initializer.h"

#include "data/recorder.h"

#include <memory>
#include <string>

namespace exec {

// 成功返回 true；subscriber 为空、名字为空或 data::Recorder 拒绝时返回 false。
// name 是录制 topic 名（通常与 Channel topic 同名）。
[[nodiscard]] LIBVALLEY_EXEC_EXPORT bool
add_recorder_topic(data::Recorder& recorder, std::unique_ptr<Subscriber> subscriber,
                   std::string name, std::string schema_name = {},
                   std::string schema_encoding = "jsonschema",
                   std::string schema_data = "{}",
                   std::string message_encoding = {});

}  // namespace exec
