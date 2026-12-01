# Valley Drive

多进程自动驾驶数据流示例：

```text
supervisor   创建 Channel 共享内存并管理 attach
publisher    生成 6 路传感器数据
subscriber   realtime 订阅并统计
recorder     通过 data::Recorder 录制 MCAP
monitor      读取 supervisor metrics / channel 状态
```

## 构建

先把对应平台的 SDK 解压/放到仓库的 `dist/` 下，例如：

```text
dist/valley-1.0.0-windows-x86_64/
dist/valley-1.0.0-linux-x86_64/
```

Windows：

```powershell
.\examples\valley_drive\build.ps1
```

Linux：

```bash
./examples/valley_drive/build.sh
```

示例默认通过 `add_subdirectory` 依赖仓库根目录的 `foxglove-messages` 工程，
使用它的 ROS 2 消息编码路径：

```text
../../foxglove-messages
```

如果工程不在默认位置，设置：

```text
FOXGLOVE_MESSAGES_DIR              foxglove-messages 工程路径（CMake 变量/环境变量）
VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES  ON（默认）/ OFF（退化为本地 JSON 消息）
```

`nlohmann_json` 仍用于 `foxglove.Imu` 的 JSON 编码和 OFF 回退模式。
`asio` / `mcap` / `protobuf` 由示例目录下的本地 shim 满足：只构建
`foxglove_messages_ros2`，不构建 protobuf / mcap adapter。只有找不到
`nlohmann_json` 时，才需要设置：

```text
VALLEY_CMAKE_PREFIX_PATH   nlohmann_json 的 CMake config 目录，或 Conan generators
VALLEY_CONAN_TOOLCHAIN     Conan toolchain
```

构建目录与运行目录：

```text
build/valley_drive_win/Release/valley_drive.exe   # Windows VS generator
build/valley_drive_linux/valley_drive             # Linux / 单配置 generator

_runtime/<OS>_<ARCH>_<BuildType>/valley_drive/
  valley_drive.exe                            # Windows
  valley_drive                                # Linux
  run_demo.ps1
  run_demo.sh
  topology.json
```

`build.ps1` / `build.sh` 会自动查找 `VALLEY_SDK`、`dist/`、`sdk/` 和
`out/*_Release`；构建目录可用 `VALLEY_BUILD_DIR` 覆盖。默认 Windows 使用
`build/valley_drive_win`，Linux 使用 `build/valley_drive_linux`；不要跨 OS
复用同一个 `VALLEY_BUILD_DIR`（CMake cache 记录了生成时的绝对路径）。构建完成后可执行文件、
`run_demo` 脚本和 `topology.json` 会复制到
`_runtime/<OS>_<ARCH>_<BuildType>/valley_drive/`，例如
`_runtime/Windows_x86_64_Release/valley_drive/`；BuildType 默认 `Release`，
可用 `VALLEY_RUNTIME_BUILD_TYPE` 覆盖。`run_demo` 会优先使用该目录。

## 消息格式

示例消息基于 [Foxglove schemas](common/message/foxglove/README.md)，默认由
`foxglove-messages` 的 ROS 2 编码路径生成：

| topic | schema | MCAP encoding |
|---|---|---|
| `/sensor/camera_*` | `foxglove_msgs/msg/RawImage` | `ros2msg` + `cdr` |
| `/sensor/imu` | `foxglove.Imu` | `jsonschema` + `json` |
| `/sensor/lidar` | `foxglove_msgs/msg/LaserScan` | `ros2msg` + `cdr` |

- `camera` / `lidar` 使用 `foxglove::schemas::ros2::RawImage` /
  `LaserScan`，在 [main.cpp](main.cpp) 中把仿真消息转换成生成类型并用
  `encode()` 写入 channel。
- `foxglove-messages` 官方消息集没有 `Imu`，因此 `/sensor/imu` 仍使用
  [common/foxglove_messages.h](common/foxglove_messages.h) 的类型和
  [common/foxglove_json.h](common/foxglove_json.h) 的 JSON 编码。
- `OFF` 回退模式下 camera / lidar 也使用本地 JSON schema 和
  `RawImage.data` base64。
- 相机 topic 的 `data_size` 为 2MB，兼容 CDR 原始图像和 JSON 回退。

## 运行

运行脚本会自动查找：

```text
VALLEY_SDK
仓库 dist/valley-*-<platform>
仓库根 package 布局（bin/supervisor.exe）
旧 out/*_Release
```

并优先从 `_runtime/<OS>_<ARCH>_<BuildType>/valley_drive/` 找
`valley_drive.exe`，其次查找 `build/valley_drive_win/Release`、
`build/valley_drive_linux` 等构建目录。脚本不会修改 SDK 目录。

### Windows

可以直接运行 `_runtime` 中的副本：

```powershell
powershell -ExecutionPolicy Bypass -File `
  _runtime\Windows_x86_64_Release\valley_drive\run_demo.ps1 `
  -Duration 30
```

也可以运行源码目录中的脚本：

```powershell
powershell -ExecutionPolicy Bypass -File `
  examples\valley_drive\run_demo.ps1 `
  -Duration 30
```

显式指定 SDK 和示例可执行文件：

```powershell
powershell -ExecutionPolicy Bypass -File `
  examples\valley_drive\run_demo.ps1 `
  -ReleaseDir dist\valley-1.0.0-windows-x86_64 `
  -ExampleExe build\valley_drive_win\Release\valley_drive.exe `
  -Duration 30
```

默认启动 monitor 窗口；CI 使用：

```powershell
-Headless
```

### Linux

可以直接运行 `_runtime` 中的副本：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30
```

也可以运行源码目录中的脚本：

```bash
examples/valley_drive/run_demo.sh
```

第一个参数是运行目录，第二个是时长；使用默认的 `dist/` SDK 时第一个参数留空：

```bash
examples/valley_drive/run_demo.sh "" 30
examples/valley_drive/run_demo.sh dist/valley-1.0.0-linux-x86_64 30
```

Linux 在交互式终端中默认启动 monitor；无 TTY 或 CI 默认只输出一次快照。
强制行为：

```bash
MONITOR=1 examples/valley_drive/run_demo.sh "" 30
MONITOR=0 examples/valley_drive/run_demo.sh "" 30
```

## 手工启动

```bash
# 0. 示例可执行文件（由上面的构建步骤生成）
DRIVE=./build/valley_drive_linux/valley_drive

# 1. supervisor
./dist/valley-1.0.0-linux-x86_64/bin/supervisor \
  --config examples/valley_drive/topology.json

# 2. subscriber
$DRIVE subscriber \
  --application valley-drive \
  --duration 30

# 3. recorder
$DRIVE recorder \
  --application valley-drive \
  --duration 30 --trigger-after 5 --storage out/valley_drive

# 4. publisher
$DRIVE publisher \
  --application valley-drive \
  --duration 30

# 5. monitor
./dist/valley-1.0.0-linux-x86_64/bin/monitor \
  --application valley-drive
```

`valley_drive` 不再手写 `--address`；publisher / subscriber / recorder 都只传
`--application`，由 application 生成与 supervisor 相同的 endpoint。运行脚本会
从 `topology.json` 读取 `application`，因此改拓扑后无需再改地址。

对应 endpoint 为（由 application 生成）：

Windows：

```text
ipc://vIPC-CHN-valley-drive
```

Linux：

```text
ipc:///tmp/vIPC-CHN-valley-drive.sock
```

## 配置

`topology.json`：

```json
{
  "application": "valley-drive",
  "channel": [{
    "group": "/sensor",
    "subscriber": ["realtime", "recorder"],
    "topic": [
      {"name": "/sensor/camera_front", "subscriber": ["realtime", "recorder"]},
      {"name": "/sensor/imu", "subscriber": ["realtime", "recorder"]},
      {"name": "/sensor/lidar", "subscriber": ["realtime", "recorder"]}
    ]
  }],
  "shared": [
    {"name": "param", "size": "512B"}
  ]
}
```

Supervisor 和 `valley_drive` 的 endpoint 完全由：

```text
application = valley-drive
```

生成，不需要另外指定 `--address`。实现上使用
`serve::Address::make_ipc_address(application, socket_dir)`，与 supervisor 的
寻址规则一致。修改 application 时同时改 `topology.json`；`run_demo` 会自动
读取它并传给 publisher / subscriber / recorder / monitor。

POSIX 下如果需要改变默认的 `/tmp`，supervisor 和 `valley_drive` 都要传相同的
`--socket-dir`。

## 输出目录

运行脚本把 topology 复制到本次运行目录，而不是 SDK 目录：

```text
<current-directory>/valley_drive_<timestamp>/
  conf/topology.json
  supervisor.out/err
  subscriber.out/err
  recorder.out/err
  publisher.out/err
  valley-drive_camera_*.mcap
  valley-drive_sensor_*.mcap
  valley-drive_camera_trigger_*_manifest.json
  valley-drive_sensor_trigger_*_manifest.json
  valley-drive_trigger_*_manifest.json
```

## 角色

### publisher

获取 6 个 publisher：

```text
/sensor/camera_front
/sensor/camera_near
/sensor/camera_left
/sensor/camera_right
/sensor/imu
/sensor/lidar
```

通过 `exec::broker::Publisher::acquire_chunk()` 写入 CDR（camera / lidar）
或 JSON（imu）payload 后发布。

### subscriber

使用 `Broker::acquire_subscriber` 订阅同样 6 个 topic，统计接收数量。

### recorder

使用 `data::Recorder`，配置两个 bundle，各自独立写 MCAP：

```text
bundle camera
  topics = /sensor/camera_front /sensor/camera_near
           /sensor/camera_left /sensor/camera_right
  max_file_size = 50MB
  write_mode = ASYNC

bundle sensor
  topics = /sensor/imu /sensor/lidar
  max_file_size = 50MB
  write_mode = ASYNC
```

每个 topic 注册对应的 schema：camera / lidar 使用 `foxglove-messages` 生成的
`ros2msg` schema（`cdr`），imu 使用本地 `jsonschema`（`json`）。因此 MCAP
中的 channel 可以被 Foxglove 正确解析。

`--trigger-after` 之后会在约 1 秒的窗口内随机创建 4 个 trigger：

- 每个 trigger 都包含 `/sensor/imu` 和 `/sensor/camera_front`，再随机附带
  0–4 个其它 topic；这样每个 trigger 会同时命中 camera 和 sensor 两个 bundle；
- `before` / `after` 在 2–3 秒内随机，trigger 时间接近，因此录制窗口在时间上
  互相重叠；
- 启动时打印随机 seed 和每个 trigger 的时间、窗口、topic 数；每个 trigger
  完成时打印聚合 manifest 和文件数。

示例输出：

```text
recorder trigger seed=2649872161 count=4
trigger 1/4 at +5116ms before=3s after=2s topics=2
trigger 2/4 at +5596ms before=2s after=3s topics=4
trigger 3/4 at +5633ms before=3s after=2s topics=6
trigger 4/4 at +5691ms before=3s after=3s topics=4
trigger done: drive-trigger-1 status=COMPLETE topics=2 manifest=... files=...
```

每个 trigger 写入自己的 MCAP / manifest。

### monitor

直接读取：

```text
dsh-metrics-<application>/channel_registry
channel shm
recorder_metrics
```

显示 Topic、Subscriber、Recorder 状态。

## 说明

- 示例不依赖旧版 `valley_base` / `valley_conf`。
- 只使用当前安装包导出的：

```text
valley::data
valley::exec
valley::ipc
```

- `Synchronized<T>` 可用于 `topology.json` 中的 `shared` 区域。
