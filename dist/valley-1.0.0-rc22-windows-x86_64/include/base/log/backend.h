// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <cstddef>
#include <string>

#include "config.h"
#include "sink.h"

namespace base {

enum class Async_overflow
{
    BLOCK,
    DROP_OLDEST,
    DROP_NEWEST
};

struct Async_options
{
    std::size_t capacity = 4096;
    // 实时线程默认不阻塞在日志队列上；需要不丢日志时显式改成 BLOCK。
    Async_overflow overflow = Async_overflow::DROP_OLDEST;
};

[[nodiscard]] Sink_ptr make_file_sink(std::string path, bool append = true);
[[nodiscard]] Sink_ptr make_rotating_file_sink(Log_config config);
[[nodiscard]] Sink_ptr make_async_sink(Sink_ptr inner, Async_options options = {});

}  // namespace base
