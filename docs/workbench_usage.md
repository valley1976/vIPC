# Workbench 使用说明

`workbench` 是 SDK 1.0.0-rc24 起提供的终端工作台。它把监控、服务控制、
拓扑编辑、录制和 MCAP 回放合并到一个 TUI 中，取代旧版的 `monitor`：

```text
F1 Monitoring   进程 / topic / recorder / 周期任务监控
F2 Service      supervisor 启停（dev 本地子进程或 systemd / Windows 服务）
F3 Topology     编辑并校验拓扑 JSONC
F4 Record       托管录制器或接管外部录制器，并发送 Trigger
F5 Replay       启动 mcap_replay 回放 MCAP
```

`monitor` 在 rc24 的 SDK 包中已不再提供；旧项目里的 `monitor --once`
等价于下面这条命令：

```bash
workbench --application <application> --once
```

## 1. 启动

### 只监控

不传 `--config` 时进入 F1 Monitoring，适合替代旧 `monitor`：

```bash
workbench --application valley-drive
workbench --application valley-drive --once
```

Linux 下需要把 SDK 的 `lib/` 加入动态库搜索路径：

```bash
export LD_LIBRARY_PATH=/path/to/valley-<version>-linux-x86_64/lib
```

Windows 下 `bin/` 已在 `PATH` 中即可。

### 完整工作台

传 `--config` 后打开全部页签（默认停在 F2 Service）：

```bash
workbench --application valley-drive \
  --config examples/valley_drive/topology.json
```

常用参数：

```text
--application NAME          supervisor application，必须与配置一致
--address ADDR              显式指定 supervisor 地址
--socket-dir DIR            Linux supervisor UDS 目录，默认 /tmp
--once                      输出一次 F1 监控快照后退出；只读，不能与其他控制参数同时使用
--config FILE               topology JSONC，F2/F3/F4/F5 都需要
--profile dev|service       dev：本地子进程；service：平台服务
--supervisor-backend ...    local | systemd | windows-service
--unit UNIT                 systemd target/unit（service + systemd）
--service-name NAME         Windows 服务名（service + windows-service）
--supervisor PATH           校验/控制使用的 supervisor 可执行文件
--recorder-backend managed|external
--recorder-control ADDRESS  外部录制器控制端点，仅 external
--trigger-address ADDRESS   外部 Trigger_sink 端点，仅 external
--recorder-client NAME      托管录制器使用的 subscriber 名，默认 recorder
--recording-dir DIR         托管录制器输出目录，默认 workbench-recordings
--mcap-replay PATH          mcap_replay 可执行文件；默认取 workbench 同目录
```

`--recorder-control` / `--trigger-address` 必须配合
`--recorder-backend external`，并且都是本地 `ipc://` 地址。`--application`
不传时 workbench 会使用默认 application，监控轮询请显式传入业务应用名。

## 2. 页签和按键

终端窗口建议至少 100×30；所有页签都可用 `Ctrl+C` 退出。

### F1 Monitoring

显示整机 CPU/内存、PROCESSES、TOPICS、RECORDERS，以及 supervisor /
broker 周期任务的 ticks / miss / overrun / PRIO / AFFI / IO。

```text
↑/↓        选择进程
Tab        切换焦点（PROCESSES / TOPICS / RECORDERS）
Enter      打开选中项的详情
r          刷新
q          退出
```

### F2 Service

显示 profile、backend、target、application、state、pid、config 和最近日志。

```text
s          启动 supervisor
t          停止 supervisor
r          重启 supervisor
```

`dev` 配合 `local` 时 workbench 启动本地 supervisor 子进程。`service` 必须
搭配 `systemd` 或 `windows-service`；Linux systemd 需要 `--unit`，Windows
服务需要 `--service-name`。workbench 只管理 supervisor，业务进程由使用方
自己的启动脚本拉起。

### F3 Topology

以树形结构直接编辑 JSONC：字段、数组、对象都可增删改，保存前可调用
supervisor `--check-config` 校验。

```text
↑/↓        选择节点
Enter      编辑选中值
a          添加子项
d          删除选中项
v          校验当前配置
s          保存到 --config 指定的文件
```

校验使用 `--supervisor` 指定的可执行文件；不传时使用 workbench 同目录的
supervisor。修改配置后，需要重启 supervisor 和业务进程才会生效。

### F4 Record

页签顶部显示录制来源（managed 或 external）、host 状态、control / trigger
地址和输出目录；中部是录制器列表；底部是 Trigger 模板。

```text
h          启动托管 recorder host（需按 y 确认）  H  停止托管 recorder host
s          启动选中录制器                   x  停止选中录制器
c          把录制器 topics 复制到 Trigger 模板
n/p/b/a    编辑 Trigger name / topics / before / after（秒）
g          按当前模板发送 Trigger
r          刷新
↑/↓        选择录制器
```

托管模式下先按 `h` 再按 `y` 确认，等待页签从 `(waiting for control
endpoint)` 变为 host `running` 并出现录制器列表后，再选择录制器按 `s`
启动；host 启动期间按下的操作会被忽略。

`managed`（默认）由 workbench 启动内部 recorder host：

```bash
workbench --application valley-drive \
  --config path/to/topology.json \
  --recorder-backend managed \
  --recording-dir ./recordings
```

托管模式要求配置里存在 `recorder` 段，并且 topic 的
`subscriber` 列表包含 `--recorder-client` 的名字（默认 `recorder`）。
配置示例：

```jsonc
{
  "application": "valley-dev",
  "channel": [
    {
      "group": "/sensor",
      "subscriber": ["realtime", "recorder"],
      "topic": [
        {"name": "/sensor/imu", "ring_size": 1024, "data_size": 4096}
      ]
    }
  ],
  "recorder": [
    {
      "name": "dev",
      "bundle": [
        {
          "name": "all",
          "topic": ["/sensor/imu"],
          "write_mode": "async",
          "max_file_size": "64M",
          "max_queue_bytes": "32M"
        }
      ],
      "trigger": [{"name": "imu", "topic": ["/sensor/imu"]}]
    }
  ]
}
```

托管 recorder host 以通用 `jsonschema` 元数据写 MCAP，适合开发期快速抓包。
需要保留 ROS 2 / Foxglove schema 时，应使用业务进程自己的录制器，并把它
作为 `external` 接管（见下一节）。

`external` 模式接管已经运行、暴露了 `data::Recorder_control_server` 的录制器：

```bash
workbench --application valley-drive \
  --config path/to/topology.json \
  --recorder-backend external \
  --recorder-control ipc:///tmp/vIPC-recorder-control-valley-drive.sock \
  --trigger-address ipc:///tmp/vIPC-trigger-valley-drive.sock
```

这时 F4 的录制器列表来自外部控制端点的 `list`，`s` / `x` 调用它的
`start` / `stop`，`g` 通过 `--trigger-address` 发送 Trigger。

### F5 Replay

F5 由 workbench 启动 `mcap_replay` 子进程，编辑回放参数并控制播放。

```text
f          编辑 MCAP files（分号分隔）
m          编辑 Trigger manifest（分号分隔）
t          编辑 topic 映射（SRC=DST，分号分隔）
r          编辑回放速率
k          编辑 seek 目标（logTime ns）
l          切换 loop
s          启动 mcap_replay 子进程
p          播放        u  暂停        x  停止
j          按 seek 目标定位
g          刷新状态
```

回放要求：

- `--config` 中的 application 必须包含目标 topic；
- 源 MCAP topic 可以通过 `--topic-map` 映射到配置里的 topic；
- 回放进程默认作为新的 publisher attach。目标 topic 已有活跃 publisher 时
  需要业务进程实现 `exec::set_publisher_release_handler`，并使用
  `mcap_replay --request-release` 请求 publisher handoff；否则先停止原
  publisher，或把回放映射到未占用的 topic；
- 回放与录制的组合验证可以先在 F4 托管或 external 录制器上开始录制，
  再在 F5 播放，录制器会按 Trigger 窗口收下回放数据。

## 3. 和 valley_drive demo 配合

demo 的 `run_demo.sh` / `run_demo.ps1` 会优先用 workbench 做交互监控和
结束快照；旧 SDK 没有 workbench 时回退到 monitor。

### 只观察 demo

终端 1：

```bash
_runtime/Linux_x86_64_Release/valley_drive/run_demo.sh "" 30
```

终端 2（运行时）：

```bash
export LD_LIBRARY_PATH=dist/valley-1.0.0-rc24-linux-x86_64/lib
dist/valley-1.0.0-rc24-linux-x86_64/bin/workbench \
  --application valley-drive \
  --config examples/valley_drive/topology.json \
  --recorder-backend external \
  --recorder-control ipc:///tmp/vIPC-recorder-control-valley-drive.sock \
  --trigger-address ipc:///tmp/vIPC-trigger-valley-drive.sock
```

按 F1 看监控，按 F4 可以看到 demo 的 `valley-drive` 录制器：
按 `s` / `x` 启停录制，按 `g` 按 Trigger 模板触发录制。demo 的
`processor` 仍会按场景事件发送自己的 Trigger。

结束快照也可以直接执行：

```bash
dist/valley-1.0.0-rc24-linux-x86_64/bin/workbench \
  --application valley-drive --once
```

demo 录制器默认的 control 端点由 application 推导：

```text
Linux:   ipc:///tmp/vIPC-recorder-control-<application>.sock
Windows: ipc://vIPC-recorder-control-<application>
```

可以用 `valley_drive recorder ... --control-address ADDR` 覆盖。

### 只重启 supervisor 做回放

回放 demo 的 MCAP 时如果不想让 sensor 占用 topic，可以只启动 supervisor
（例如在 F2 Service 中 `s`），再用 F5 播放录制文件。F4 的 external 模式
需要 demo 的 recorder 进程同时运行；若只做回放，可以直接用
`--mcap-replay` 子进程加 F1 观察 topic 是否恢复发布。

## 4. 排障

| 现象 | 处理 |
|---|---|
| `workbench: --application ... does not match config application` | 让 `--application` 与配置里的 `application` 一致 |
| `workbench: workbench options require --config` | F2–F5 必须传 `--config` |
| F4 提示 `no host running` | managed 模式先按 `h` 启动 host；external 模式检查 `--recorder-control` 端点是否可用 |
| `no configured subscriber name for topic` | 在 topology 的 group/topic `subscriber` 中加入 `--recorder-client` 的名字 |
| F5 回放无法 attach publisher | 停止原 publisher，或实现 publisher release handler 并使用 `--request-release` |
| 监控全为 DOWN / 无数据 | 确认 `--application`、`--socket-dir` 和 supervisor 实际 endpoint 一致；Linux 可检查 `/tmp/vIPC-CHN-<application>.sock` |
| 修改拓扑后不生效 | F3 保存后重启 supervisor；涉及 shm 布局变化时先清掉旧共享内存 |

`workbench --once` 输出的是只读快照，不能同时使用 Record / Replay 等控制项。
