# Valley SDK

Valley 的独立使用者仓库：用户文档、示例和 benchmark。

核心实现仓库只保留库实现、测试、设计文档和发布脚本。本仓库只通过发布产物
使用 Valley：

```text
find_package(...)
Conan package
dist/valley-<version>-<platform>.<ext>
```

不包含、也不引用 Valley 源码树。

## 目录

```text
docs/          使用者文档
examples/      可独立编译的示例
benchmarks/    基于公开 API 的性能基准
ci/            SDK 验证脚本
dist/          本地 SDK（已忽略，不提交）
```

## 获取 SDK

从核心仓库的 release 产物获取：

```text
valley-<version>-linux-x86_64.tar.gz
valley-<version>-linux-aarch64.tar.gz
valley-<version>-windows-x86_64.zip
```

解压到仓库根目录的 `dist/` 下（`dist/` 已忽略，不提交）：

```text
dist/valley-<version>-<platform>/
```

也可以设置 `VALLEY_SDK` 指向任意解压目录：

```bash
export VALLEY_SDK=/path/to/valley-<version>-<platform>
```

Windows：

```powershell
$env:VALLEY_SDK = 'C:\path\to\valley-<version>-windows-x86_64'
```

示例 build 脚本会优先使用 `VALLEY_SDK`，否则自动查找 `dist/`。

## 构建示例

```bash
cd examples/minimal
./build.sh
```

Windows：

```powershell
cd examples\minimal
.\build.ps1
```

`build.sh` / `build.ps1` 会自动尝试：

```text
VALLEY_SDK
仓库根下的 dist/valley-*-<platform>
仓库根下的 sdk/ 目录
仓库根下的 out/*_Release
```

`examples/minimal` 包含 `channel`、`event`、`Synchronized`、`serve` 四个最小示例；
其中 `minimal_serve` 只在 SDK 提供 `serve` package 时构建。

从仓库根也可以构建全部示例：

```bash
./examples/build.sh
```

```powershell
.\examples\build.ps1
```

## 构建 / 运行 valley_drive 示例

`valley_drive` 依赖 `data` / `exec` / `ipc`，先构建：

```powershell
.\examples\valley_drive\build.ps1
```

Linux：

```bash
./examples/valley_drive/build.sh
```

默认还需要仓库根目录的 `foxglove-messages` 工程；不在默认路径时设置
`FOXGLOVE_MESSAGES_DIR`，或用 `VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=OFF` 回退到
本地 JSON 消息。`nlohmann_json` 仍是必需项；`mcap` / `asio` / `protobuf`
由示例的本地 shim 处理。如果找不到 `nlohmann_json`，再设置
`VALLEY_CMAKE_PREFIX_PATH` 或 `VALLEY_CONAN_TOOLCHAIN`；细节见
[examples/valley_drive/README.md](examples/valley_drive/README.md)。

然后运行 `_runtime` 中的副本：

```powershell
powershell -ExecutionPolicy Bypass -File `
  _runtime\Windows_x86_64_Release\valley_drive\run_demo.ps1 -Duration 30
```

Linux：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30
```

L3 性能 profile：

```bash
VALLEY_DRIVE_RUN_DIR=/home/<user>/valley_runs \
_runtime/Linux_x86_64_Release/valley_drive/run_l3.sh "" 30
```

构建 examples 后，可执行文件（以及 valley_drive 的 `run_demo` / `run_l3`
脚本、demo/L3 的 topology 和 scenario）会复制到仓库根
`_runtime/<OS>_<ARCH>_<BuildType>/`：例如
`_runtime/Windows_x86_64_Release/minimal/`、
`_runtime/Windows_x86_64_Release/valley_drive/`。运行脚本会自动从 `dist/`
查找 SDK 的 `supervisor` / `workbench`（旧 SDK 回退到 `monitor`），优先从平台
运行目录查找示例可执行文件；
topology、scenario 和录制产物都写到本次运行目录，不会修改 SDK 目录。

`valley_drive` 实现「谷道通勤」场景，并通过 profile 支持功能验证和 L3
性能验证：`demo` 使用 4 路 640×480 相机和 4 个事件；`l3` 使用 8 路
1280×720 相机、2 路 LiDAR、5 路 Radar 和 6 个事件。`sensor` 进程以
200Hz 单车模型驱动传感器；`processor` 进程消费数据、统计指标并通过
Trigger_client 发送 Trigger；`recorder` 进程用 Trigger_sink 接收 Trigger
并录制 MCAP bundle。camera / lidar 使用 ROS 2 `RawImage` / `LaserScan`，其余使用
Foxglove JSON schema。详细验收方式和内容校验见
[examples/valley_drive/README.md](examples/valley_drive/README.md)。

SDK 1.0.0-rc24 起 `monitor` 已合并进 `workbench`：`workbench --application
valley-drive` 进入监控，`--once` 输出一次快照；加 `--config` 后还可以控制
supervisor、编辑拓扑、录制和回放。完整用法见
[docs/workbench_usage.md](docs/workbench_usage.md)。

## Benchmark

```bash
cd benchmarks
./build.sh                 # 编译并依次运行全部 benchmark
./build/channel_bench      # 也可以单独运行
./build/event_bench
./build/synchronized_bench
./build/serve_bench
```

Windows：

```powershell
cd benchmarks
.\build.ps1
```

`build.ps1` 会编译并依次运行；VS 多配置生成器的可执行文件在 `build\Release\` 下。
benchmark build 脚本也会按与示例相同的规则查找 `dist/` 里的 SDK。

| benchmark | 内容 |
|---|---|
| `channel_bench` | `ipc::Channel` publish + 每个 subscriber read 的吞吐 |
| `event_bench` | `ipc::Event` emit 吞吐、同线程 emit+wait、跨线程唤醒延迟 |
| `synchronized_bench` | `ipc::Synchronized` 的 apply / try_apply 开销与竞争吞吐 |
| `serve_bench` | `serve::Server` / `serve::Client` RPC 往返时延（IPC / TCP） |

benchmark 只使用公开头，不引用核心源码。各 benchmark 的参数见
[benchmarks/README.md](benchmarks/README.md)。`serve_bench` 需要 SDK 提供
`serve` package；没有时构建会跳过它。当前 Windows 机器的一组实测结果见
[docs/benchmark_results.md](docs/benchmark_results.md)。

## 验证

```bash
VALLEY_SDK=/path/to/sdk ./ci/verify.sh
```

验证内容：

```text
find_package
minimal example 编译运行
benchmark 编译运行
```

## 版本

示例和 benchmark 应固定到某个 Valley release 版本。升级 SDK 时同步更新
`docs/` 和 `ci/` 中的版本说明。

当前示例和文档已按 `1.0.0-rc24` 同步：demo runner 使用 `workbench` 监控，
demo recorder 暴露 `data::Recorder_control_server` 供 workbench external
录制模式接管。
