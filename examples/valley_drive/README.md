# valley_drive：谷道通勤

`valley_drive` 是一个 Linux 多进程车载数据采集仿真示例，支持两个 profile：

```text
demo   —— 功能验证：4 相机 640×480@10Hz + 1 LiDAR，4 个 Trigger
l3     —— 性能验证：8 相机 1280×720@15Hz + 2 LiDAR + 5 Radar，6 个 Trigger
```

进程：

```text
supervisor
broker      —— 周期任务 metrics，供 workbench 显示 Broker 行
sensor      —— 场景车辆模型 + 传感器，发布感知数据
processor   —— 消费数据、统计频率/延迟/skew，并发送 Trigger
recorder    —— Trigger_sink 接收 Trigger，异步录制 MCAP bundle，
               并暴露 Recorder_control_server 供 workbench 接管
workbench   —— supervisor / broker / topic 状态监控快照（旧 monitor）
```

场景约 30s：自检 → 城市巡航 → 红灯停起步 → 隧道 → 前车切入 AEB →
湿滑弯道 → 靠边停车。L3 profile 额外包含 `sensor_degraded` 和
`redundancy_switch` 安全事件。

## 构建（WSL）

本示例的 Linux 构建必须在 WSL 中执行：

```bash
./examples/valley_drive/build.sh
```

启用可选 Fast CDR 后端：

```bash
VALLEY_CMAKE_PREFIX_PATH=/path/to/fastcdr \
VALLEY_DRIVE_USE_FASTCDR=ON \
./examples/valley_drive/build.sh
```

脚本自动从 `dist/valley-*-linux-<arch>`、`sdk/`、`out/*_Release` 查找 SDK。
默认构建目录为 `build/valley_drive_linux`，可用 `VALLEY_BUILD_DIR` 覆盖。

依赖：

- Valley SDK：`valley::data` / `exec` / `ipc` / `serve`
- `nlohmann_json`
- 仓库根目录的 `foxglove-messages`
  - 只启用 ROS 2 编码路径
  - `VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES` 控制双路径
  - `FOXGLOVE_MESSAGES_DIR` 可覆盖路径
  - `VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=OFF` 回退到本地 JSON
- 可选 Fast CDR：`VALLEY_DRIVE_USE_FASTCDR=ON`，默认关闭
  - 需要 `fastcdr >= 2`；可把安装前缀加入 `VALLEY_CMAKE_PREFIX_PATH`
  - 公共接口为 `valley_drive::encode_cdr()` / `publish_cdr()`
  - 默认后端仍是 `foxglove-messages` 生成的 XCDR1 编码器，不增加依赖

构建完成后复制到：

```text
_runtime/Linux_x86_64_Release/valley_drive/
  valley_drive
  run_demo.sh
  topology.json
  topology_l3.json
  scenario.json
  scenario_l3.json
  run_l3.sh
```

## 运行

功能验证 profile：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30
```

L3 性能 profile（Linux/WSL ext4 录制）：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_l3.sh "" 30
```

L3 模式未设置 `VALLEY_DRIVE_RUN_DIR` 时默认写入 `~/valley_runs`；
需要长期保留时显式指定 ext4 目录。

第一个参数是 SDK 目录（留空自动查找），第二个参数是运行秒数。
`run_l3.sh` 等价于：

```bash
VALLEY_DRIVE_MODE=l3 run_demo.sh "" 30
```

运行脚本会：

1. 清理残留的 `/dev/shm/vIPC-chan-<app>`、`sem.vIPC-notify-FAULT`、
   `valley-metrics-<app>`、`/tmp/dsh-channel-1000/<app>/active.json` 和
   `/tmp/vIPC-trigger-<app>.sock`、`/tmp/vIPC-recorder-control-<app>.sock`；
2. 启动 supervisor；
3. 启动 broker；
   - `main_loop` 20ms
   - `health_check` 1000ms
   - `metrics_flush` 500ms
   - `watchdog` 100ms
4. 启动 recorder（Trigger_sink），再启动 processor（Trigger_client），
   最后启动 sensor；
5. 等待进程结束并执行 workbench `--once`（旧 SDK 回退到 monitor）；
6. 把 topology、scenario、日志和 MCAP 写入
   `valley_drive_<时间戳>_<pid>/`；`VALLEY_DRIVE_RUN_DIR` 可指定 ext4 目录。

sensor 在启动后延迟 0.5s 再启动设备，recorder 的触发窗口依赖 topology
的 ring 容量。recorder 和 processor 必须使用同一个 `--trigger-address`。
L3 profile 的默认 ring 只保证 3s 预录，不能直接把 `before` 改大。

## Scenario

[scenario.json](scenario.json) 是 demo 场景定义；[scenario_l3.json](scenario_l3.json)
是 L3 场景，额外包含 `sensor_degraded` 和 `redundancy_switch` 事件。
CMake 构建时把 `scenario.json` 逐字嵌入生成的 `scenario_builtin.h`，文件
缺失或解析失败时使用内置副本。`segments` 为空视为解析失败。

关键结构：

```json
{
  "segments": [
    {"t0": 0.0, "t1": 2.0, "v0": 0.0, "v1": 12.0,
     "steer": 0.0, "lux": [500.0, 12000.0],
     "bump": 0.01, "gnss": true}
  ],
  "events": [
    {"name": "camera_occluded", "t": 18.0, "severity": 3, "duration": 0.6},
    {"name": "aeb_triggered", "t": 23.2, "severity": 4, "duration": 0.1},
    {"name": "slippery_road", "t": 26.5, "severity": 3, "duration": 0.5},
    {"name": "driver_takeover", "t": 29.0, "severity": 4, "duration": 0.1}
  ],
  "lead_vehicle": {
    "distance0": 30.0, "cut_in_t": 22.8, "cut_in_distance": 18.0,
    "brake_t": 23.0, "brake_decel": 6.0
  },
  "origin": {"latitude": 31.2304, "longitude": 121.4737, "altitude": 4.0}
}
```

- 速度按 segment 线性插值，光照用 smoothstep，事件在 200Hz 车辆线程中
  到时刻触发一次；
- 自行车模型：`yaw_rate = v*tan(steer)/L`，`L=2.7m`；
- 前车在 `cut_in_t` 切到 `ego+18m`，在 `brake_t` 以 `6m/s²` 独立减速；
- 相机前置遮挡只在 `camera_occluded` 窗口；
- 隧道段 `gnss=false`，GNSS 输出 `NO_FIX`。

## Topics

`topology.json` 使用 `application=valley-drive`：

| topic | schema | 频率 | ring × data_size |
|---|---|---|---|
| `/sensor/camera_{front,near,left,right}` | `foxglove_msgs/RawImage` | 10Hz | 256 × 2MB |
| `/sensor/imu` | `foxglove.Imu` | 200Hz | 4096 × 4KB |
| `/sensor/lidar` | `foxglove_msgs/LaserScan` | 10Hz | 256 × 64KB |
| `/sensor/gnss` | `foxglove.LocationFix` | 5Hz | 128 × 4KB |
| `/vehicle/ego_state` | `foxglove.Odometry` | 100Hz | 2048 × 4KB |
| `/vehicle/chassis` | `foxglove.JointState` | 50Hz | 1024 × 1KB |
| `/event/driving_event` | `foxglove.Log` | 事件驱动 | 32 × 4KB |

相机和 LiDAR 使用 `ros2msg` + `cdr`，其余为 `jsonschema` + `json`。
notification `FAULT` 声明事件名。`topology.json` 还声明
`broker` 周期任务（`main_loop` / `health_check` / `metrics_flush` /
`watchdog`）由 `broker` 进程 claim。sensor / processor / recorder 各自
claim 一个 `process_heartbeat` 周期任务，因此 workbench 显示四个
`kind=BRK` 的 Broker 行和各任务的 ticks/miss/overrun/exec_max。
普通 sensor/vehicle topic 不再重复声明 `subscriber`，直接继承 group 的
`realtime` / `recorder` / `recorder_pull`；只有 `/event/driving_event` 保留
自己的 `realtime` / `event_watcher` / `event_pull` 覆盖。

L3 profile 使用 [topology_l3.json](topology_l3.json) 和
[scenario_l3.json](scenario_l3.json)：

```text
8 camera 1280×720@15Hz   ring 256 × 1MB
2 LiDAR 2048 点@10Hz      ring 128 × 64KB
5 Radar @20Hz             ring 256 × 32KB
IMU/GNSS/Ego/Chassis
event
```

L3 的 `FAULT` 额外包含 `sensor_degraded` 和 `redundancy_switch`。

## Sensor model

- **车辆状态**：200Hz 单车模型线程维护 `Ego_state`，所有传感器从同一个
  `snapshot()` 拷贝，保证物理一致；
- **相机**：640×480 `mono8`，亮度随 lux、条纹密度随车速；前相机遮挡时全黑；
  1% 随机丢帧；时间戳加 N(0, 1.5ms) 抖动。相机调度严格为 10Hz，因此
  1% 丢帧后 processor 实测接收频率约为 9.9Hz（这是丢帧，不是降频）。
  L3 多相机共享同一帧的只读基帧缓存，每帧只生成一次像素，各 topic
  复制基帧并按相机覆盖遮挡/元数据。
- **IMU**：200Hz，动力学角速度/加速度 + 零偏漂移 + 高斯噪声 + 路面 bump；
  z 轴含 9.81；
- **LiDAR**：360 点，道路边界按曲率圆弧近似，前车 AABB slab 求交；
  <1m 或 >80m 无回波，湿滑段按 bump 提高丢点概率；
- **GNSS**：FIX_3D 时由 origin + 里程换算，2cm 噪声；隧道段冻结坐标、
  协方差放大、速度置零；
- **Odometry / Chassis**：同一 Ego_state 的 100Hz / 50Hz 输出，底盘量放入
  Odometry metadata，转向柱输出 JointState。
- **L3**：8 路 1280×720@15Hz；2 路 2048 点 LiDAR；5 路 Radar JSON；
  GNSS 10Hz；相机 ring 和 Radar data_size 按 L3 拓扑放大。

## Recorder

demo profile 三个 bundle：

```text
camera  4 路相机
lidar   /sensor/lidar
vehicle imu + gnss + ego_state + chassis
```

L3 profile 四个 bundle：

```text
camera  8 路相机
lidar   2 路 LiDAR
radar   5 路 Radar
vehicle imu + gnss + ego_state + chassis
```

全部 ASYNC，独立 `max_queue_bytes`。camera 使用独立 `thread_lane`，
lidar/vehicle 共用 `sensors` lane；L3 每个 bundle 独立 lane。recorder 启用
rc23 的 `sync_on_close` 和启动时的不完整 MCAP 扫描。周期 fdatasync 默认关闭，
避免在 demo 中放大 recorder 的写抖动。
`/event/driving_event` 不进入 bundle；
processor 用独立 event watcher（pull subscriber）把事件转换成
`data::Trigger`，再通过 `Trigger_client` 发到 recorder 的 `Trigger_sink`：

demo：

| 事件 | before | after | topics |
|---|---:|---:|---|
| `camera_occluded` | 2s | 2s | 4 相机 |
| `aeb_triggered` | 5s | 3s | 全量 9 |
| `slippery_road` | 3s | 3s | 车辆 4 |
| `driver_takeover` | 10s | 1s | 全量 9 |

L3：

| 事件 | before | after | topics |
|---|---:|---:|---|
| `camera_occluded` | 2s | 2s | 8 相机 |
| `aeb_triggered` | 3s | 2s | 全量 19 |
| `slippery_road` | 2s | 2s | 车辆 4 |
| `driver_takeover` | 3s | 1s | 全量 19 |
| `sensor_degraded` | 1s | 1s | 全量 19 |
| `redundancy_switch` | 2s | 2s | 全量 19 |

recorder 的 sink handler 调用 `Recorder::record()`，并输出
`written/dropped/segments/pre_roll_truncated/late`。

recorder 同时启动 `data::Recorder_control_server`，默认端点为
`ipc:///tmp/vIPC-recorder-control-<application>.sock`（Windows 为
`ipc://vIPC-recorder-control-<application>`），可用 `--control-address`
覆盖。workbench 的 F4 Record 用 `--recorder-backend external` 接管它，
可以查看 `list`、执行 `start` / `stop`，并向同一个 Trigger_sink 发 Trigger。

新版 SDK 的 `Trigger_sink::start(serve::Event_loop&)` 由 main 线程驱动前台
event loop，不再创建 sink 线程；旧版 SDK 缺少该重载时自动回退到
`Trigger_sink::start()` 的后台 loop。

## Processor

processor 每个 topic 独立 reader/handler 和统计；消息时间戳解析：

- 相机/LiDAR：CDR 头部 `abs-4` 对齐基准，传感器时间戳在 payload 偏移 +4；
- 其它：JSON `timestamp`。

触发事件由 processor 的 event watcher 处理，经 `Trigger_client` 发送。
输出实测频率、端到端延迟 p50/p99，以及最新 2s 窗口的最近邻中位 skew：

```text
skew cam-imu=... lidar-imu=... cam-lidar=...
```

## 内容验证

WSL 没有 mcap Python 库，使用自带无依赖解析器：

```bash
python3 examples/valley_drive/verify_mcap.py \
  valley_drive_<时间戳>_<pid>
```

验证内容：

- 遮挡窗口相机灰度 = 0，窗口外 >0.25；
- GNSS 隧道内 `NO_FIX`，隧道后 `FIX_3D`；
- EGO 巡航约 12m/s，AEB 后接近刹停；
- IMU AEB 段 ax 约 -4m/s²，隧道 ay 与 `v*yaw_rate` 一致；
- LiDAR 正前方巡航接近前车距离，AEB 后递减。

verifier 会自动识别 demo 的 `/sensor/camera_front` / `/sensor/lidar`
和 L3 的 `/sensor/camera_front_center` / `/sensor/lidar_front_roof`。

## 已知运行注意

- 每次运行前必须清理残留共享内存，否则会出现
  `Channel layout mismatch` / `active config hash mismatch`；`run_demo.sh`
  已自动处理。
- 宿主机负载过高可能让相机管线降频或出现 `PARTIAL_PRE_ROLL`，属于环境
  瞬态；在正常负载下运行验收。
- L3 profile 必须把录制目录放到 ext4（`VALLEY_DRIVE_RUN_DIR`）；`/mnt/d`
  的 9p 写带宽不足以承载 8 路 720p 数据。
- 当前 PC 上 L3 profile 只用于功能/链路验证；8×720p15 已可能让 CPU 饱和并
  出现 `PARTIAL_PRE_ROLL`，性能结论应在原生 Linux 高配机器上得出。

## Workbench

SDK 1.0.0-rc24 起 `monitor` 由 `workbench` 取代。运行 demo 时
`run_demo.sh` / `run_demo.ps1` 会自动用 workbench 做交互监控和结束快照；
也可以手动启动：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30

# 另一个终端
export LD_LIBRARY_PATH=dist/valley-1.0.0-rc24-linux-x86_64/lib
dist/valley-1.0.0-rc24-linux-x86_64/bin/workbench \
  --application valley-drive \
  --config examples/valley_drive/topology.json \
  --recorder-backend external \
  --recorder-control ipc:///tmp/vIPC-recorder-control-valley-drive.sock \
  --trigger-address ipc:///tmp/vIPC-trigger-valley-drive.sock
```

F1 看监控，F4 列表中的 `valley-drive` 就是本示例的 recorder；`s` / `x`
启停录制，`g` 按模板发送 Trigger。F3 可以编辑并校验 topology，F5 可以
拉起 `mcap_replay` 回放录制文件。回放时若目标 topic 仍被 sensor 占用，
需要先停止 sensor，或由业务 publisher 实现 release handler 并使用
`--request-release`。完整按键和参数见
[docs/workbench_usage.md](../../docs/workbench_usage.md)。
