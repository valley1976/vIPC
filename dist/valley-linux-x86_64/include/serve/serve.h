// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

// serve 的伞形头文件：只包含公开门面与基础设施。
// TCP / IPC / RPC 的实现头文件在 src/ 下，不再对外暴露。

#include "address.h"
#include "client.h"
#include "event_loop.h"
#include "message.h"
#include "server.h"
#include "session_base.h"
#include "status.h"
#include "steady_timer.h"
#include "types.h"
