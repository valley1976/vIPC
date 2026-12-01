// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"

// 当前线程的调用栈快照。
//
// 用法：
//   exec::Stack_trace_manager::initialize();
//   const exec::Stack_trace trace;
//   std::cout << trace;
//   exec::Stack_trace_manager::cleanup();
//
// Linux 默认用 backtrace + dladdr 解析 module/function；filename/line 需要
// 额外的 BFD 支持，当前不启用。Windows 使用 DbgHelp，需先 initialize()。

#include <cstdint>
#include <iosfwd>
#include <sstream>
#include <string>
#include <vector>

namespace exec {

class LIBVALLEY_EXEC_EXPORT Stack_trace
{
public:
    struct Frame
    {
        void* address = nullptr;
        std::string module;
        std::string function;
        std::string filename;
        int line = 0;

        [[nodiscard]] std::string string() const
        {
            std::ostringstream stream;
            stream << *this;
            return stream.str();
        }

        friend std::ostream& operator<<(std::ostream& stream,
                                        const Frame& frame);
    };

    // skip：跳过当前调用之上的栈帧数量。
    explicit Stack_trace(int skip = 0);

    Stack_trace(const Stack_trace&) = default;
    Stack_trace(Stack_trace&&) noexcept = default;
    ~Stack_trace() = default;

    Stack_trace& operator=(const Stack_trace&) = default;
    Stack_trace& operator=(Stack_trace&&) noexcept = default;

    [[nodiscard]] const std::vector<Frame>& frames() const noexcept
    {
        return frames_;
    }

    [[nodiscard]] std::string string() const
    {
        std::ostringstream stream;
        stream << *this;
        return stream.str();
    }

    friend std::ostream& operator<<(std::ostream& stream,
                                    const Stack_trace& trace);

private:
    std::vector<Frame> frames_;
};

// Windows 的 DbgHelp 符号处理器是进程级资源；Linux 下为空操作。
// 必须在捕获栈之前 initialize()，进程退出前 cleanup()。
class LIBVALLEY_EXEC_EXPORT Stack_trace_manager
{
public:
    Stack_trace_manager(const Stack_trace_manager&) = delete;
    Stack_trace_manager(Stack_trace_manager&&) = delete;
    Stack_trace_manager& operator=(const Stack_trace_manager&) = delete;
    Stack_trace_manager& operator=(Stack_trace_manager&&) = delete;
    ~Stack_trace_manager() = default;

    // 失败时抛 std::runtime_error（Windows 符号处理器初始化失败）。
    static void initialize();
    static void cleanup() noexcept;

    [[nodiscard]] static bool initialized() noexcept;

private:
    Stack_trace_manager() = default;
};

}  // namespace exec
