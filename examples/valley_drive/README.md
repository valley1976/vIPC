# valley_drive：谷道通勤

`valley_drive` 是一个多进程车载数据采集仿真示例：

```text
supervisor
broker      —— 周期任务 metrics，供 monitor 显示 Broker 行
sensor      —— 场景车辆模型 + 6 类传感器，发布感知数据
processor   —— 消费数据、统计频率/延迟/skew，并发送 Trigger
recorder    —— Trigger_sink 接收 Trigger，录制 3 个 MCAP bundle
monitor     —— supervisor / broker / topic 状态快照
```

场景约 30s：自检 → 城市巡航 → 红灯停起步 → 隧道 → 前车切入 AEB →
湿滑弯道 → 靠边停车。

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
  scenario.json
```

## 运行

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30
```

第一个参数是 SDK 目录（留空自动查找），第二个参数是运行秒数。运行脚本会：

1. 清理残留的 `/dev/shm/vIPC-chan-<app>`、`sem.vIPC-notify-FAULT`、
   `valley-metrics-<app>`、`/tmp/dsh-channel-1000/<app>/active.json` 和
   `/tmp/vIPC-trigger-<app>.sock`；
2. 启动 supervisor；
3. 启动 broker；
   - `main_loop` 20ms
   - `health_check` 1000ms
   - `metrics_flush` 500ms
   - `watchdog` 100ms
4. 启动 recorder（Trigger_sink），再启动 processor（Trigger_client），
   最后启动 sensor；
5. 等待进程结束并执行 monitor `--once`；
6. 把 topology、scenario、日志和 MCAP 写入
   `valley_drive_<时间戳>_<pid>/`。

sensor 在启动后延迟 0.5s 再启动设备，recorder 的 `before=10s` 触发窗口
依赖 topology 的 ring 容量。recorder 和 processor 必须使用同一个
`--trigger-address`。

## Scenario

[scenario.json](scenario.json) 是唯一场景定义；CMake 构建时把它逐字嵌入
生成的 `scenario_builtin.h`，文件缺失或解析失败时使用内置副本。
`segments` 为空视为解析失败。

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
notification `FAULT` 声明四个事件名。`topology.json` 还声明
`broker` 周期任务（`main_loop` / `health_check` / `metrics_flush` /
`watchdog`）由 `broker` 进程 claim。sensor / processor / recorder 各自
claim 一个 `process_heartbeat` 周期任务，因此 monitor 显示四个
`kind=BRK` 的 Broker 行和各任务的 ticks/miss/overrun/exec_max。

## Sensor model

- **车辆状态**：200Hz 单车模型线程维护 `Ego_state`，所有传感器从同一个
  `snapshot()` 拷贝，保证物理一致；
- **相机**：640×480 `mono8`，亮度随 lux、条纹密度随车速；前相机遮挡时全黑；
  1% 随机丢帧；时间戳加 N(0, 1.5ms) 抖动。相机调度严格为 10Hz，因此
  1% 丢帧后 processor 实测接收频率约为 9.9Hz（这是丢帧，不是降频）。
- **IMU**：200Hz，动力学角速度/加速度 + 零偏漂移 + 高斯噪声 + 路面 bump；
  z 轴含 9.81；
- **LiDAR**：360 点，道路边界按曲率圆弧近似，前车 AABB slab 求交；
  <1m 或 >80m 无回波，湿滑段按 bump 提高丢点概率；
- **GNSS**：FIX_3D 时由 origin + 里程换算，2cm 噪声；隧道段冻结坐标、
  协方差放大、速度置零；
- **Odometry / Chassis**：同一 Ego_state 的 100Hz / 50Hz 输出，底盘量放入
  Odometry metadata，转向柱输出 JointState。

## Recorder

三个 bundle：

```text
camera  4 路相机
lidar   /sensor/lidar
vehicle imu + gnss + ego_state + chassis
```

全部 ASYNC，独立 `max_queue_bytes`。camera 使用独立 `thread_lane`，
lidar/vehicle 共用 `sensors` lane；recorder 启用 rc23 的
`sync_on_close` 和启动时的不完整 MCAP 扫描。周期 fdatasync 默认关闭，
避免在 demo 中放大 recorder 的写抖动。
`/event/driving_event` 不进入 bundle；
processor 用独立 event watcher（pull subscriber + `skip_to_latest`）把事件
转换成 `data::Trigger`，再通过 `Trigger_client` 发到 recorder 的
`Trigger_sink`：

| 事件 | before | after | topics |
|---|---:|---:|---|
| `camera_occluded` | 2s | 2s | 4 相机 |
| `aeb_triggered` | 5s | 3s | 全量 9 |
| `slippery_road` | 3s | 3s | 车辆 4 |
| `driver_takeover` | 10s | 1s | 全量 9 |

recorder 的 sink handler 调用 `Recorder::record()`，并输出
`written/dropped/segments/pre_roll_truncated/late`。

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

## 已知运行注意

- 每次运行前必须清理残留共享内存，否则会出现
  `Channel layout mismatch` / `active config hash mismatch`；`run_demo.sh`
  已自动处理。
- 宿主机负载过高可能让相机管线降频或出现 `PARTIAL_PRE_ROLL`，属于环境
  瞬态；在正常负载下运行验收。
