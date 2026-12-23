// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

// base 公开 API 伞头。可选适配器（spdlog/fmt/std::format）不在此包含。
#include "aligned_allocator.hpp"
#include "export.h"
#include "log/backend.h"
#include "log/config.h"
#include "log/context.h"
#include "log/log.h"
#include "log/logger.h"
#include "log/record.h"
#include "log/severity.h"
#include "log/sink.h"
#include "static_string.h"
#include "tcp/tcp_sink.h"
