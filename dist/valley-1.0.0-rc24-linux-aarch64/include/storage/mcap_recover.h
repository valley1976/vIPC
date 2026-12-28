// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <cstdint>
#include <string>

#include "storage/export.h"

namespace storage {

struct Recover_options
{
    // 覆盖已存在的输出文件；默认不覆盖。
    bool overwrite = false;
};

struct Recover_result
{
    bool ok = false;
    // 输入文件在某个 record 处被截断；已恢复截断前的完整数据。
    bool truncated = false;
    std::uint64_t messages = 0;
    std::uint64_t metadata_count = 0;
    std::uint64_t attachments = 0;
    // 输出文件大小（字节）。
    std::uint64_t bytes_written = 0;
    std::string error;
    // 成功但输入被截断时的说明；error 只用于失败。
    std::string warning;
};

// 从可能被截断的 MCAP 中顺序恢复消息，写出一个新的完整 MCAP。
// 只保留截断前完整 chunk 内的消息；不修改输入文件。
[[nodiscard]] LIBVALLEY_STORAGE_EXPORT Recover_result
recover_mcap(const std::string& input, const std::string& output,
             const Recover_options& options = {});

}  // namespace storage
