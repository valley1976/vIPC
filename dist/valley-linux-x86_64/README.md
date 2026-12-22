# Valley 运行与排障手册

> 面向值班/运维和接手维护者。
> 先按“现象 -> 检查 -> 修复”执行，不要先改代码。
> 版本基线：`1.0.0-rc2`。

## 1. 启动前检查

### 1.1 配置检查

```bash
supervisor --check-config --config /etc/dsh-channel/topology.json
```

输出示例：

```text
application=valley-drive
socket_dir=/tmp
groups=1
topics=3
shared=1
notifications=1
recorders=0
```

失败时返回非 0，并输出具体错误。先修配置，不要带病启动。

### 1.2 必需条件

```text
application 在同一主机唯一
endpoint 路径/管道名未被占用
Linux 下 /run/dsh-channel 或 /tmp/dsh-channel-<uid> 可写
配置中的 subscriber 白名单与客户端一致
Conan/FTXUI/nlohmann_json 依赖在当前机器可用
```

## 2. 正常启停

### Linux 前台

```bash
supervisor --config /etc/dsh-channel/topology.json
```

单实例：

```bash
supervisor --no-ha --config /etc/dsh-channel/topology.json
```

主备：

```bash
# 两个进程使用同一配置
supervisor --config /etc/dsh-channel/topology.json
supervisor --config /etc/dsh-channel/topology.json
```

第一个 active，第二个 standby。

### Windows

```powershell
supervisor.exe --config C:\dsh-channel\topology.json
```

服务模式：

```powershell
supervisor.exe --install-service --config C:\dsh-channel\topology.json
supervisor.exe --uninstall-service
```

### monitor

```bash
monitor --application valley-drive
monitor --application valley-drive --once
monitor --address ipc://vIPC-CHN-valley-drive
```

## 3. HA 排障

### 3.1 先看角色和 epoch

```bash
cat /run/dsh-channel/<application>/active.json
```

非 root 回退：

```bash
cat /tmp/dsh-channel-$(id -u)/<application>/active.json
```

关注：

```text
mode=active/standby/stopped
epoch
pid
config_hash
```

### 3.2 active 不退出、standby 不接管

```text
1. 检查第一个进程是否仍持有 supervisor.lock
2. 检查两个进程 config_hash 是否一致
3. 检查 standby 是否收到 SIGTERM 或 watchdog 超时
4. 检查 /run 是否可写；不可写会回退到 /tmp
```

### 3.3 接管后客户端不恢复

```text
1. Broker 是否仍在 publish/read
2. 失败后是否只返回 false，但没有继续调用
3. supervisor 是否复用了同名 shm/region
4. notification/wakeup 是否在 failover 后重新 acquire
5. 日志中是否有 region changed / attach failed
```

Broker 的 control attach 有有界重试和 acquire timeout；已有 pull Subscriber/Reader 在 supervisor 重启后继续使用，新的 acquire 会重新 attach。notification/event 不重放；data region 重建后需要重启业务进程。

## 4. attach 失败

| 返回 | 原因 | 处理 |
|---|---|---|
| `UNKNOWN_TOPIC` | 配置没有该 topic | 检查 topology 和拼写 |
| `NOT_SUBSCRIBED` | 客户端不在 subscriber 白名单 | 改配置或客户端名 |
| `NO_PUBLISHER_SLOT` | 已有 publisher | 确认是否有旧进程未退出 |
| `NO_SUBSCRIBER_SLOT` | subscriber 容量不足 | 增大配置或减少订阅者 |
| `BAD_REQUEST` | payload/字符串字段非法 | 检查客户端版本和 request |
| 连接错误 | endpoint 不对/未启动 | 检查 application/socket-dir |

## 5. 数据收不到/丢数据

```text
1. monitor --once 看 publisher_attached / subscriber_attached
2. 看 subscriber_lag / dropped
3. 确认 publisher 是否返回 true
4. 确认 subscriber handler 是否在 unpin 前拷贝 payload
5. 看 ring_size 和 payload_size 是否过小
6. 看是否有进程在 failover 后没有继续读
```

不要直接改 `Channel` 内存布局；先确认配置和版本一致。

## 6. 录制失败

```text
1. 检查 Trigger 是否真的触发
2. 检查 recorder 是否在 Broker::stop() 前释放
3. 检查 MCAP 文件/目录权限和磁盘空间
4. 检查 topic 是否在 bundle 中重复
5. 检查 manifest/trigger 状态
6. 检查 Trigger_sink IPC/TCP 对端
```

TCP Trigger 没有 TLS/认证，只能用于可信网络。

## 7. 包运行失败

### Linux

```bash
sha256sum -c SHA256SUMS
tar -tzf valley-1.0.0-rc2-linux-x86_64.tar.gz | head
```

```bash
cmake -S consumer -B build \
  -DCMAKE_PREFIX_PATH=/path/to/valley-1.0.0-rc2-linux-x86_64
cmake --build build
LD_LIBRARY_PATH=/path/to/package/lib ./build/consumer
```

### Windows

```powershell
Get-FileHash .\valley-1.0.0-rc2-windows-x86_64.zip -Algorithm SHA256
Expand-Archive .\valley-1.0.0-rc2-windows-x86_64.zip .\valley
```

`find_package` 失败先检查：

```text
lib/cmake/<module>/<module>Config.cmake
CMAKE_PREFIX_PATH
DLL 是否在 PATH
```

## 8. 常用诊断命令

```bash
# 配置
supervisor --check-config --config topology.json

# 端点/共享内存
ls -l /tmp/vIPC-CHN-*.sock
ls -l /dev/shm | grep vIPC

# HA
cat /run/dsh-channel/<application>/active.json
cat /tmp/dsh-channel-$(id -u)/<application>/active.json

# 监控
monitor --application <application> --once

# 测试
ctest --test-dir build/Linux_x86_64_Release/tools -R supervisor
ctest --test-dir build/Linux_x86_64_Release/tools -R broker
```

Windows：

```powershell
Get-Process supervisor,monitor
Get-ChildItem \\.\pipe\ | Where-Object Name -like '*vIPC*'
ctest --test-dir build\Windows_x86_64_Release\tools -C Release -R supervisor
```

## 9. 升级前检查

```text
1. 读 CHANGELOG.md
2. 备份配置
3. 确认 ABI/API 是否变化
4. 先停 standby，再停 active
5. 替换二进制/包
6. 用 --check-config 校验配置
7. 启动 active，再启动 standby
8. 检查 active.json、monitor、attach
```

### 9.1 rc18 起：旧实例锁 shm 的可选清理

rc18 之前，supervisor 的实例互斥用一块独立的共享内存：

```text
Linux:   /dev/shm/vIPC-lock-<hash>     （hash = fnv1a64(application) 的十进制）
Windows: 命名 file mapping              （进程退出/句柄关闭后自动消失）
```

rc18 起改用文件锁（`exec::supervisor::Instance_lock`），不再创建也不再读取这块 shm。
升级后它只是残留的孤儿段，**留着无害**（每个约一页），需要干净现场时可选删除。

清理前提（缺一不可）：

```text
1. 所有 rc17 supervisor 已停止（包括 standby）；运行中的旧进程仍依赖它做互斥
2. 确认没有 rc17 版本 supervisor 进程（pgrep 后按二进制路径/版本核对）
3. 只是升级残留，不是正在被新版本使用（新版本锁在文件系统里）
```

Linux：

```bash
# 先看有哪些
ls -l /dev/shm | grep 'vIPC-lock-'

# 确认无旧 supervisor 后删除
rm -f /dev/shm/vIPC-lock-*
```

Windows：

```text
不需要操作。命名 file mapping 没有对应的文件，最后一个句柄关闭后由内核回收。
```

新版本的锁文件位置（排查时看这里，不要再看 `/dev/shm`）：

```text
Linux:   /run/dsh-channel/<application hash>.lock
         或 /tmp/dsh-channel-<uid>/<application hash>.lock（/run 不可写时）
          HA 另有 <HA 目录>/<application>/supervisor.lock
Windows: %LOCALAPPDATA%\valley\<application hash>.lock
```

### 9.2 rc18 起：数据区布局变化，旧数据区必须重建

rc18 把 `recorder_metrics` / `channel_registry` / `periodic` 三个 region 并入了
数据区 `vIPC-chan-<application>`。**布局与旧版本不兼容**，bootstrap 会校验
`region_count` 和 `total_size`：

```text
bootstrap layout mismatch
或
refusing stale data region vIPC-chan-<app>: size ... != ...
```

升级步骤：

```text
1. 停掉所有旧 supervisor（active + standby）和客户端
2. 确认没有进程还映射着数据区
3. 删除旧数据区
4. 用新二进制启动 supervisor（会重新创建数据区）
```

Linux：

```bash
ls -l /dev/shm | grep 'vIPC-chan-'
rm -f /dev/shm/vIPC-chan-*
```

Windows：

```text
命名 file mapping 随最后一个句柄关闭自动消失；停掉所有进程后无需手工删除。
```

旧的 `valley-metrics-<application>`（如果存在）在 rc18 中已不再使用，可按 §9.1
的方式一并清理。

## 10. 升级路径

如果排障发现是代码缺陷：

```text
1. 用最小配置复现
2. 保留 supervisor/客户端日志
3. 记录 revision、版本、平台
4. 加回归测试
5. 再改实现
```

不要在未复现的情况下直接改共享内存布局、token 语义或 HA 状态文件格式。
