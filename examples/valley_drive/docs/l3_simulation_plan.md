# valley_drive L3/L3+ 仿真验证方案

> 注：SDK 1.0.0-rc24 起 `monitor` 已合并到 `workbench`；下文出现的
> `monitor` 指 workbench 的 F1 监控能力。

## 1. 目标

本方案只验证 **发布订阅 + 数据录制 + 事件触发** 架构在 L3/L3+ 数据规模下是否胜任，不追求真实感知算法或车辆动力学精度。

要回答四个问题：

1. 高码率、多传感器、多速率数据能否稳定发布和订阅；
2. Trigger 能否在安全事件发生时完整捕获预录和后录数据；
3. recorder 能否持续写 MCAP，不丢消息、不阻塞实时链路；
4. 当前 PC 能覆盖到哪一档，成本是多少。

非目标：

- 不做真实 CV/LiDAR 感知；
- 不做多机分布式；
- 不做生产级故障恢复；
- Windows 不在目标范围内，只做 Linux。

## 2. 当前基线

当前 `valley_drive`：

```text
sensor       4 相机 640×480@10Hz + 1 LiDAR@10Hz + IMU/GNSS/Ego/Chassis
processor    10 topic 订阅、频率/延迟/skew、Trigger_client
recorder     Trigger_sink + camera/lidar/vehicle 3 bundle
monitor      Broker/进程/topic 状态
```

本机实测：

| 项目 | 实测 |
|---|---|
| CPU | Intel i5-1035G1，4 核/8 线程，约 1.0GHz |
| 宿主机内存 | 16GB |
| WSL 可用内存 | 7.7GiB |
| `/dev/shm` | 3.9GB |
| WSL ext4 可用空间 | 934GB |
| `/mnt/d` 可用空间 | 62GB |
| WSL ext4 512MB fdatasync | 约 0.96GB/s |
| `/mnt/d` 512MB fdatasync | 约 89MB/s |

结论：**录制目录必须放 WSL ext4，不能放 `/mnt/d`。**

## 3. 方案选择

### 方案 A：单 sensor 进程直接放大

把 8 路相机、2 路 LiDAR、5 路 Radar 都放进一个 `sensor` 进程。

优点：

- 改动最小；
- topology/trigger 结构不变。

缺点：

- 相机生成、LiDAR、车辆数据共享一个进程的 CPU 和故障域；
- 单进程线程数和调度压力大；
- 无法验证分组发布订阅和独立故障。

### 方案 B：传感器分组多进程（选中）

```text
camera_sensor   8 路相机
lidar_sensor    2 路 LiDAR
vehicle_sensor  IMU/GNSS/Ego/Chassis + 5 路 Radar
processor       全量消费、指标、Trigger_client
recorder        Trigger_sink + 4 个 bundle
supervisor
broker
monitor
```

优点：

- 相机、LiDAR、车辆/雷达独立 CPU 和故障域；
- 更接近 L3 的分组数据源；
- 可以单独停掉一个 sensor，验证 `sensor_degraded` 和 `redundancy_switch`；
- recorder 可以按 bundle 分 lane，互不阻塞。

缺点：

- 进程数从 3 个业务进程增加到 5 个；
- topology、启动脚本、monitor 需要扩展；
- 共享内存总量更高。

### 方案 C：多机分布式

不作为第一阶段。当前没有跨机时钟、网络和部署需求；先把单机 Linux 架构验证清楚。

### 方案 D：数据回放

适合回归和压测，但不适合验证“模拟感知数据”的生成链路。第二阶段可作为固定回放输入补充。

**选择：方案 B。**

## 4. 目标架构

```text
supervisor
broker
  ├─ camera_sensor    8 × RawImage
  ├─ lidar_sensor     2 × LaserScan
  ├─ vehicle_sensor   IMU/GNSS/Ego/Chassis + 5 × RadarScan
  ├─ processor        订阅全部 topic，统计指标，发送 Trigger
  └─ recorder         Trigger_sink，4 个 bundle 异步写入
monitor
```

### 4.1 传感器配置

#### 相机

```text
数量       8
分辨率     1280×720
编码       mono8
频率       15Hz（默认 L3-lite）/ 30Hz（L3 压测）
命名       camera_front_center
           camera_front_left
           camera_front_right
           camera_left
           camera_right
           camera_rear_left
           camera_rear_right
           camera_rear_center
```

前相机遮挡事件只影响 `camera_front_center`；其它相机保持正常。

#### LiDAR

```text
数量       2
线数       128
每线点数   2048
频率       10Hz
命名       lidar_front_roof
           lidar_rear_roof
```

#### Radar

```text
数量       5
频率       20Hz
命名       radar_front_long
           radar_front_left
           radar_front_right
           radar_rear_left
           radar_rear_right
schema     foxglove.RadarScan（本地 JSON schema）
```

#### 车辆

```text
IMU       200Hz
GNSS      10Hz
Ego       100Hz
Chassis   50Hz
```

### 4.2 Topic 数量

```text
8 camera + 2 lidar + 5 radar + 4 vehicle + 1 event = 20 topics
```

Topic 表：

| Topic | Schema | 频率 |
|---|---|---:|
| `/sensor/camera_*` | `foxglove_msgs/RawImage` | 15/30Hz |
| `/sensor/lidar_*` | `foxglove_msgs/LaserScan` | 10Hz |
| `/sensor/radar_*` | `foxglove.RadarScan` | 20Hz |
| `/sensor/imu` | `foxglove.Imu` | 200Hz |
| `/sensor/gnss` | `foxglove.LocationFix` | 10Hz |
| `/vehicle/ego_state` | `foxglove.Odometry` | 100Hz |
| `/vehicle/chassis` | `foxglove.JointState` | 50Hz |
| `/event/driving_event` | `foxglove.Log` | 事件 |

### 4.3 数据量估算

以 720p mono8 为例：

```text
单帧        1280×720×1 = 921,600B
8 路 @15Hz  8×921600×15 ≈ 110.6MB/s
8 路 @30Hz  8×921600×30 ≈ 221.2MB/s
2 路 LiDAR 2×128×2048×16×10 ≈ 83.9MB/s
其它        ≈ 20MB/s
```

汇总：

| Profile | 原始带宽 | 30s 数据 |
|---|---:|---:|
| L3-lite 720p15 | ~195MB/s | ~5.9GB |
| L3 720p30 | ~305MB/s | ~9.2GB |
| L3+ 1080p30 | ~580MB/s | ~17.4GB |

### 4.4 共享内存与 ring

建议 ring：

```text
camera  128 帧/路  8×128×0.92MB ≈ 944MB
lidar   128 帧/路  2×128×4.19MB ≈ 1.07GB
radar   128 帧/路  5×128×32KB   ≈ 20MB
vehicle 1–2 秒历史              ≈ 20MB
                                   合计 ≈ 2.1GB
```

加上 recorder 队列约 1GB，总共享内存约 3GB。  
WSL `/dev/shm` 只有 3.9GB，属于可用但无余量。

720p30 时 camera ring 128 帧只覆盖 4.27s，因此预录窗口必须控制在 3s 左右。

### 4.5 Trigger 规则

| 事件 | before | after | topics |
|---|---:|---:|---|
| `camera_occluded` | 2s | 2s | 8 相机 |
| `aeb_triggered` | 3s | 2s | 全量 |
| `slippery_road` | 2s | 2s | 车辆 |
| `driver_takeover` | 3s | 1s | 全量 |
| `sensor_degraded` | 1s | 1s | 受影响组 |
| `redundancy_switch` | 2s | 2s | 全量 |

### 4.6 录制 bundle

```text
camera_bundle   8 相机      独立 lane
lidar_bundle    2 LiDAR     独立 lane
radar_bundle    5 Radar     独立 lane
vehicle_bundle  IMU/GNSS/Ego/Chassis
```

每个 bundle 独立 `max_queue_bytes`、文件大小和写入线程。  
`/event/driving_event` 不进入 bundle，只作为触发源。

### 4.7 监控

- monitor 显示 supervisor、broker、camera_sensor、lidar_sensor、vehicle_sensor、processor、recorder；
- 每个业务进程 claim `process_heartbeat`；
- processor 输出 topic 频率、p50/p99、skew；
- recorder 输出 written/dropped/segments/pre_roll_truncated/late；
- 增加 CSV 采样：CPU、RSS、线程数、磁盘写带宽。

## 5. Profile 与适用范围

### L3-lite（默认，当前 PC 可验证）

```text
8 × 720p @15Hz
2 × LiDAR @10Hz
5 × Radar @20Hz
pre-roll 3s
```

预期：

- 带宽约 195MB/s；
- ext4 写有 4–5 倍余量；
- CPU 约 3–5 个逻辑核；
- 30s 约 6GB；
- 适合做功能、trigger、soak 和故障注入。

### L3（当前 PC 压测档）

```text
8 × 720p @30Hz
2 × LiDAR @10Hz
pre-roll 3s
```

这是当前 PC 的极限档。预计 CPU 和共享内存都很紧，需要实测；如果丢帧，优先降相机帧率或减少录制相机数。

### L3+（原生 Linux，不在 WSL 默认范围）

```text
8 × 1080p @30Hz
2 × LiDAR @10Hz
pre-roll 5s
```

预计需要：

- 8 核以上 CPU；
- 32GB 内存；
- `/dev/shm` ≥8GB；
- NVMe 持续写 ≥1GB/s。

当前 PC 的 4 核 1.0GHz + 7.7GB WSL 不适合这档。

## 6. 实现改动

### 6.1 配置

扩展 `scenario.json`：

```json
{
  "profile": {
    "name": "l3_lite",
    "camera_count": 8,
    "camera_width": 1280,
    "camera_height": 720,
    "camera_hz": 15,
    "lidar_count": 2,
    "radar_count": 5
  }
}
```

CMake 继续把 `scenario.json` 嵌入 `scenario_builtin.h`。

### 6.2 代码

- `common/scenario.h/.cpp`：解析 profile；
- `common/topics.h`：根据 profile 生成 topic 列表；
- `main.cpp`：
  - `camera_sensor`：8 路相机线程；
  - `lidar_sensor`：2 路 LiDAR；
  - `vehicle_sensor`：IMU/GNSS/Ego/Chassis + 5 Radar；
  - `processor`：20 topic 订阅、事件 watcher、Trigger_client；
  - `recorder`：4 bundle、Trigger_sink 前台 loop；
- `topology.json`：20 topic、4 bundle、6 trigger 事件、4 个 broker metrics；
- `verify_mcap.py`：适配 8 相机、2 LiDAR、Radar、6 trigger；
- `run_demo.sh`：Linux-only，启动 recorder → processor → 3 sensor → monitor；
- 录制目录强制在 ext4（`VALLEY_DRIVE_RUN_DIR`），禁止默认写 `/mnt/d`。

### 6.3 测试脚本

新增 `bench_l3.sh`：

- 运行 30s 功能测试；
- 运行 3/10 分钟 soak；
- 采样 recorder 指标、订阅指标、CPU/RSS/磁盘；
- 生成 CSV 和 summary。

## 7. 验收标准

功能：

```text
6/6 trigger COMPLETE
late=0
pre_roll_truncated=0
recorder.err 为空
CONTENT VERIFICATION PASSED
```

性能（L3-lite）：

```text
publisher 丢帧           0
subscriber 丢消息        0
recorder dropped         0
订阅 p99                 <10ms
skew                     <5ms
trigger→sink 接收延迟     <100ms
CPU 平均                 <80%
磁盘写带宽余量           >2x
```

压力（L3 720p30）：

- 30Hz 下允许 recorder queue 有峰值，但 `dropped` 必须为 0；
- 如果 `dropped>0`，记录瓶颈在 CPU、内存还是磁盘，并给出降级档。

## 8. 成本

### 运行时

| 项目 | L3-lite | L3 720p30 | L3+ 1080p30 |
|---|---:|---:|---:|
| 原始带宽 | ~195MB/s | ~305MB/s | ~580MB/s |
| 30s 数据 | ~6GB | ~9GB | ~17GB |
| 10min 数据 | ~117GB | ~183GB | ~350GB |
| 共享内存 | ~2.1GB+队列 | ~2.1GB+队列 | ~4GB+队列 |
| CPU | 3–5 核 | 4–7 核 | 8 核+ |
| 内存 | 6–8GB | 8GB+ | 16–32GB |
| 磁盘 | ext4 ≥500MB/s | ext4 ≥1GB/s | NVMe ≥1GB/s |

### 工程

- 多 sensor 分组和 topic 扩展：1 天
- topology/bundle/trigger：1 天
- processor 和 verifier 扩展：1 天
- soak/fault/benchmark：1–2 天
- 合计约 4–5 人日；当前 PC 调优另计。

## 9. 风险与对策

| 风险 | 对策 |
|---|---|
| WSL `/dev/shm` 3.9GB 不够 | 720p15、pre-roll 3s、减少 ring/queue；L3+ 用原生 Linux |
| `/mnt/d` 只有 89MB/s | 录制目录强制 ext4；需要 Windows 访问时事后复制 |
| 4 核 1GHz CPU 不够 | 先 15Hz；图像生成简化；必要时 4 相机全量 + 4 相机抽录 |
| 20 个订阅线程 CPU 高 | 按传感器组消费，减少轮询线程；使用 notification |
| MCAP 写放大 | 单 lane 独立、异步队列、`sync_on_close`，关闭周期 fsync |
| Trigger 延迟 | 前台 sink loop 50ms tick 改 10ms；trigger 队列监控 |
| 进程数增加 | monitor heartbeat + 独立故障注入 |

## 10. 实施顺序

1. 先落 **L3-lite**：8×720p15、2 LiDAR、5 Radar、4 bundle、6 trigger；
2. 跑 30s 功能 + 3 分钟 soak；
3. 升到 720p30，测量 CPU/磁盘/丢帧；
4. 加 `sensor_degraded` / `redundancy_switch` 故障注入；
5. 最后在原生 Linux 上验证 1080p30，不纳入默认 WSL demo。

## 11. 当前实现状态

当前代码已支持：

- `demo`：4 相机 640×480@10Hz，功能验收；
- `l3`：8 相机 1280×720@15Hz、2 LiDAR、5 Radar、6 trigger；
- 两套 topology/scenario；
- 4 个 L3 recorder bundle；
- `run_l3.sh` 和 `VALLEY_DRIVE_RUN_DIR`；
- 相机共享只读基帧缓存：每帧只生成一次像素，各相机复制后独立加时间戳、
  frame_id 和遮挡处理。

当前 L3 profile 仍复用 `sensor` 进程承载三组传感器；`camera_sensor` /
`lidar_sensor` / `vehicle_sensor` 的多进程分组是下一阶段优化，不阻塞本次
“完整 trigger 窗口录制 + 低丢包”目标。

本机 8×720p15 实测会出现 CPU 饱和和部分 `PARTIAL_PRE_ROLL`，因此本机只做
功能/链路验证；L3 性能结论应在原生 Linux 高配机器上给出。

## 12. 结论

当前 PC 可以完成 **L3-lite 架构验证**，并有机会验证 720p30 压测档；不适合 1080p30 8 路长期录制。

推荐的默认目标是：

```text
8 × 720p15 + 2 LiDAR10 + 5 Radar20
4 bundles
6 triggers
pre-roll 3s
WSL ext4 录制
```

这套目标能覆盖 L3 数据规模的关键验证点，同时把当前硬件成本控制在可执行范围。
