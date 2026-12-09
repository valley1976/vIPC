// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "exec/export.h"

// 崩溃时把诊断信息写入文本 dump 文件。
//
// 用法：
//   exec::Crash_dump::install({"dump", "valley-driver"});
//   ... crash ...
//   exec::Crash_dump::uninstall();
//
// install() 会尝试初始化 Stack_trace_manager（Windows DbgHelp）；失败时仍安装
// handler，dump 只保留地址。uninstall() 不 cleanup 符号处理器，进程退出前可
// 单独调用 Stack_trace_manager::cleanup()。
//
// dump 是 best-effort：信号处理路径会分配内存并调用符号解析，不能在堆已损坏
// 或 async-signal-safe 要求严格的场景下保证成功；生产环境仍应保留 core dump。

#include <string>

namespace exec {

struct Crash_dump_options
{
    // dump 目录；不存在时尝试创建。
    std::string directory = ".";
    // 文件名前缀：<prefix>_<YYYYmmdd_HHMMSS_mmm>_<pid>.dump
    std::string prefix = "valley";
};

class LIBVALLEY_EXEC_EXPORT Crash_dump
{
public:
    Crash_dump(const Crash_dump&) = delete;
    Crash_dump(Crash_dump&&) = delete;
    Crash_dump& operator=(const Crash_dump&) = delete;
    Crash_dump& operator=(Crash_dump&&) = delete;
    ~Crash_dump() = delete;

    // 安装 SIGSEGV/SIGABRT/SIGFPE/SIGILL/SIGBUS（Linux）或
    // unhandled exception filter（Windows）。重复调用无副作用。
    [[nodiscard]] static bool install(
        const Crash_dump_options& options = {});

    // 恢复默认处理；不删除已经生成的 dump。
    static void uninstall() noexcept;

    // 立即写一份当前线程的 dump，返回实际文件路径；失败返回空字符串。
    [[nodiscard]] static std::string write(const std::string& reason = {});
};

}  // namespace exec
