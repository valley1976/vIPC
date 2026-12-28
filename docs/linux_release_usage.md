# Linux Release 安装与使用

> SDK 1.0.0-rc24 起 `monitor` 已合并到 `workbench`；本文命令按
> `workbench` 更新，详见 [workbench_usage.md](workbench_usage.md)。

## 1. 安装位置

```text
out/Linux_x86_64_Release/
  bin/
  lib/
  include/
  lib/cmake/
  lib/systemd/system/
```

安装命令：

```bash
./scripts/build.sh -p all
./scripts/build.sh -p data
./scripts/build.sh -p storage
```

`all` 包含 base、tools、exec、ipc；`data` 和 `storage` 单独安装。

## 2. Supervisor

```bash
./out/Linux_x86_64_Release/bin/supervisor --config topology.json
```

同时在另一个终端启动 workbench：

```bash
./out/Linux_x86_64_Release/bin/workbench --application valley-demo
```

Linux IPC 地址示例：

```text
ipc:///tmp/vIPC-CHN-<application>.sock
```

## 3. Workbench 监控

```bash
./out/Linux_x86_64_Release/bin/workbench --application valley-demo
```

一次性输出：

```bash
./out/Linux_x86_64_Release/bin/workbench --application valley-demo \
  --once
```

加 `--config topology.json` 后可在同一个 TUI 中控制 supervisor、编辑拓扑、
录制和回放。Workbench 直接读取：

```text
dsh-metrics-<application>/channel_registry
  -> channel shm
  -> subscriber cursor/dropped/metrics
  -> recorder_metrics
```

`STATS_METHOD` 仅作为 fallback。

## 4. Demo

```bash
valley/data/examples/multi_topic_demo/run_demo.sh \
  out/Linux_x86_64_Release 70
```

无界面环境也使用同一个脚本；Linux 脚本不自动启动工作台 UI，
运行期间可另开 workbench 监控。

`recording_demo`：

```bash
./out/Linux_x86_64_Release/bin/recording_demo \
  --config valley/data/examples/recording_demo/recording_config.json \
  --out out/recording_demo_run
```

## 5. CMake

```cmake
set(CMAKE_PREFIX_PATH
    "/mnt/d/projects/DSH_valley/out/Linux_x86_64_Release"
    CACHE STRING "")

find_package(data REQUIRED)
find_package(exec REQUIRED)
find_package(ipc REQUIRED)

target_link_libraries(app PRIVATE
    valley::data
    valley::exec
    valley::ipc)
```

导出的 CMake target 仍使用 `valley::` namespace：

```text
valley::data
valley::exec
valley::ipc
valley::serve
valley::ipc
valley::storage_mcap
```

## 6. systemd

安装包包含：

```text
out/Linux_x86_64_Release/lib/systemd/system/supervisor@.service
out/Linux_x86_64_Release/lib/systemd/system/dsh-publisher@.service
out/Linux_x86_64_Release/lib/systemd/system/dsh-subscriber@.service
```

示例：

```bash
sudo cp out/Linux_x86_64_Release/lib/systemd/system/supervisor@.service \
  /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now supervisor@valley-demo
```

具体 ExecStart / 配置文件由部署方调整。

## 7. 测试

```bash
./build/Linux_x86_64_Release/bin/data_test
./build/Linux_x86_64_Release/bin/mcap_writer_test
./build/Linux_x86_64_Release/bin/supervisor_test
./build/Linux_x86_64_Release/bin/broker_test
./build/Linux_x86_64_Release/bin/monitor_provider_test
```

或：

```bash
./scripts/build.sh -p data --test
./scripts/build.sh -p storage --test
./scripts/build.sh -p tools --test
```

## 8. 兼容性

Channel 共享内存格式：

```text
FORMAT_VERSION 7
```

需要一起升级：

```text
supervisor
broker
recorder
workbench
```

旧共享内存需要重新创建。
