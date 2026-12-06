# 常见问题与速查

> 用法：先按"现象"在表里定位，再看对应小节。90% 的初学者问题都在第 1、2 节。

---

## 1. 按现象查

| 现象 | 最可能的原因 | 先做什么 |
|---|---|---|
| CMake 找不到 `ipc` / `exec` | `CMAKE_PREFIX_PATH` 指错层级 | 指到 SDK 根目录，不是 `lib/cmake` |
| 编译报 `C4819` / 奇怪的语法错误 | 源码非 UTF-8 或没加 `/utf-8` | 存成 UTF-8 无 BOM，保留 `/utf-8` |
| 运行报缺 `ipc.dll` / `libipc.so` | 动态库不在搜索路径 | Windows 加 `PATH`，Linux 加 `LD_LIBRARY_PATH` |
| `exec::initialize()` 返回 false | supervisor 没起 / application 不一致 / 拓扑没读到 | 先起 supervisor，核对名字，`--check-config` 看拓扑 |
| `acquire_*` 返回空 | topic 不存在 / 不在白名单 / 槽位满 / client 重复 | 对照第 3 课错误码表 |
| 订阅端收不到数据 | 没 `make_reader`、没循环 `try_read`、publisher 没发 | 见第 2 节 |
| 数据少了、`dropped` 涨 | 读者慢或 ring 太小 | 加 `ring_size`、提速、或明确用 `try_read_latest` |
| 录制文件打不开 / 全是 unknown schema | schema 三件套写错 | 见第 4 课 |
| `acquire_workset_executor` 的 `locked()` 是 false | 已有别的进程/线程持着 executor | 退掉重复的进程，或改成 `Task` 只调度（第 5 课） |
| `schedule()` 成功但任务没执行 | 没有执行方在 `poll()` / `poll_wait()` | 起 executor 并 `freeze_tasks()` 后轮询 |
| 想用拓扑 `shared` 区域 | rc18 起用 `exec::create_shared<T>` / `acquire_shared<T>`（或 seqlock）；在此之前没有公开入口 | 先 `initialize` + attach 一个 topic，再 create/acquire（第 5 课 6.2） |
| `create_shared` 抛 already initialized | 区域已被初始化过 | 后续进程改用 `acquire_shared<T>` |
| serve 请求没有回调 | 方法号没注册 / 没连上 / 超时 | 看 `register_method` 返回值与 `on_connected`（第 6 课） |
| serve 回调里卡住或崩溃 | 在 loop 线程阻塞，或 `Server`/`Client` 不是 `shared_ptr` | 用 `post()` 投递，对象用 `shared_ptr` 托管 |
| 第二次运行 attach 失败 | 上次进程没退干净，管道/共享内存残留 | 全部退掉再起 supervisor |
| 改了拓扑不生效 | 拓扑只在启动时读一次 | 重启 supervisor |

---

## 2. 收不到数据：按这条链逐段确认

```text
① 拓扑里有这个 topic 吗？
     supervisor --check-config --config topology.json
        ↓
② supervisor 起来了吗？窗口有没有报错？
        ↓
③ 客户端 attach 上了吗？
     monitor --application <app> --once   看 publisher_attached / subscriber_attached
        ↓
④ publisher 的 publish() 真的返回 true 吗？
        ↓
⑤ subscriber 拿到 reader 了吗？循环里在调 try_read() 吗？
        ↓
⑥ 两端用的是同一个 application / 同一个 topic 字符串吗？
```

第 ③ 步是最省时间的一步：monitor 上能看到谁 attach 了，就不用猜。

---

## 3. 构建与链接

### 明明装了 SDK，find_package 还是失败

```powershell
# 看 SDK 里到底有什么
Get-ChildItem "$SDK\lib\cmake" | Select-Object Name

# 显式指定，排除环境变量干扰
cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK" --fresh
```

`--fresh`（CMake 3.24+）会丢掉旧 cache。CMake 的 cache 会记住上一次的路径，换 SDK 后
不 `--fresh` 经常会继续用旧路径。

### 该链接哪个 target

| 你要用的头 | target | 包 |
|---|---|---|
| `ipc/channel.h`、`ipc/publisher.h`、`ipc/event.h`、`ipc/workset.hpp` | `valley::ipc` | `ipc` |
| `exec/initializer.h`、`exec/workset_runtime.hpp` | `valley::exec` | `exec` |
| `data/recorder.h`、`data/trigger.h` | `valley::data` | `data` |
| `serve/serve.h` | `valley::serve` | `serve` |

### 绝对不要做的事

```text
× 直接 include 别的模块 src/ 下的头
× 把 C++ 标准开到 20 或更高（SDK 是 C++17 编译的，混用会出奇怪问题）
× 把不同 rc 版本的 dll 和 lib 混用（rc17 的 ipc.dll + rc18 的 ipc.lib 之类）
× 在头文件里 using namespace
```

查版本：

```powershell
Get-Content "$SDK\VERSION"
```

---

## 4. 容量怎么估

共享内存在 supervisor 启动时**一次性**分配，常驻不释放。估算：

```text
每条 topic ≈ ring_size × (payload_size + 64B) + 约 15KB 固定开销
```

用 `valley_drive` 的拓扑算一遍：

| topic | ring_size | data_size | 占用 |
|---|---|---|---|
| 4 × camera | 32 | 2 MB | 4 × 32 × 2MB ≈ 256 MB |
| imu | 1024 | 4 KB | 1024 × 4KB ≈ 4 MB |
| lidar | 256 | 64 KB | 256 × 64KB ≈ 16 MB |
| 合计 | | | **≈ 276 MB** |

三条经验：

1. `ring_size` 不需要大：它只决定"最坏能缓多少条"。1 秒的数据量通常足够。
2. `data_size` 按**最大可能帧**算，宁大勿小；变长消息用 `set_size()` 缩小实际长度。
3. 相机这种 2MB/帧的，`ring_size` 翻倍内存就翻倍，别拍脑袋填 1024。

---

## 5. 平台差异

| 项 | Windows | Linux |
|---|---|---|
| 控制端点 | `ipc://vIPC-CHN-<app>`（命名管道） | `ipc:///tmp/vIPC-CHN-<app>.sock` |
| 改端点目录 | 不适用 | `--socket-dir`，supervisor 和客户端都要一致 |
| 主备 | 不支持 | 默认启用；`--no-ha` 关掉 |
| 安装服务 | `--install-service` / `--uninstall-service` | systemd |
| 动态库路径 | `PATH` | `LD_LIBRARY_PATH` 或 RPATH |
| 残留清理 | 进程全退即可 | 残留 socket 文件可直接删 |

---

## 6. 性能常识（避免常见误解）

| 说法 | 对不对 | 说明 |
|---|---|---|
| `publish()` 会把数据拷给每个订阅者 | ❌ | 只写一次共享内存，订阅者各自读 |
| 订阅者慢了会把写者拖慢 | ❌ | 写者只会覆盖旧槽位，慢的一方自己丢帧 |
| `emit()` 会执行业务回调 | ❌ | 只置位 + 唤醒 |
| handler 里可以做耗时操作 | ❌ | 会拖住读取线程，进而丢帧/涨延迟 |
| 不用 `unpin()` 也没事 | ❌ | 长时间会卡住槽位复用 |
| 录制和业务在同一线程 | ❌ | Recorder 有独立线程，pull 模式 |

---

## 7. 命令速查

```powershell
# 环境
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'
$env:PATH = "$SDK\bin;$env:PATH"

# 拓扑校验（改完拓扑第一件事）
supervisor --check-config --config topology.json

# 启动 / 单实例 / 改端点目录
supervisor --config topology.json
supervisor --no-ha --config topology.json
supervisor --socket-dir /run/valley --config topology.json

# 监控
monitor --application my-app
monitor --application my-app --once
monitor --address ipc://vIPC-CHN-my-app

# 示例（完整链路）
powershell -ExecutionPolicy Bypass -File examples\valley_drive\build.ps1
powershell -ExecutionPolicy Bypass -File examples\valley_drive\run_demo.ps1 -Duration 30
```

Linux 把 `supervisor` / `monitor` 去掉 `.exe` 即可。

---

## 8. 接下来读什么

| 你想 | 读 |
|---|---|
| 整体架构、分层、非目标 | [../architecture.md](../architecture.md) |
| 一次 attach / publish 的完整调用链 | [../core_paths.md](../core_paths.md) |
| 现场部署、排障、HA | [../runbook.md](../runbook.md) |
| 实时调优（绑核、优先级、页锁定） | [../rt_guidelines.md](../rt_guidelines.md) |
| 测试怎么跑 | [../testing.md](../testing.md) |
| 公开 API 清单 | `valley-sdk/docs/api_surface.md` |
| Channel 为什么这么设计 | `valley/ipc/docs/channel_design.md` |
| 事件位图与通知池 | `valley/ipc/docs/event_design.md`、`notification_pool_design.md` |
| 录制与 Trigger | `valley/data/docs/recorder_design.md`、`trigger_recording_design.md` |
| 实现细节（可选，不属于 SDK 使用面） | `valley/ipc/src/channel_impl.h`，先看 `read_next()` 和 `publish()` |

---

## 9. 整门课的自检

全部能做到，就算入门了：

- [ ] 能一句话说清 Valley 是什么，并画出 supervisor / Broker / Channel / Recorder 的关系
- [ ] 能说出数据面和控制面各走什么通道、为什么这样分
- [ ] 能在自己的 CMake 工程里 `find_package(ipc)` 并跑通一个 Channel 程序
- [ ] 能解释 slot / 位置 / 游标 / pin 四个词，并说清 `unpin` 的必要性
- [ ] 能写一段带 payload 的发布代码，知道 payload 里不能放什么
- [ ] 能解释 `emit` 不执行 handler 的原因
- [ ] 能给 `Synchronized<T>` 选一个合法的 T，并说明为什么
- [ ] 能写 `topology.json`，用 `--check-config` 校验，起 supervisor，用 monitor 验证 attach
- [ ] 能背出 `UNKNOWN_TOPIC` / `NOT_SUBSCRIBED` / `NO_PUBLISHER_SLOT` / `DUPLICATE_CLIENT` 的含义
- [ ] 能说清 `schedule()` 与 `poll()` 的分工，以及为什么一个 workset 只能有一个 executor
- [ ] 能说清 serve 和 Channel 的边界：什么该走 RPC、什么该走共享内存
- [ ] 能打开录出来的 MCAP，并说清 `dropped` / `pre_roll_truncated` 的区别

有任何一条卡住，回到对应那一课的自检，或者把你的配置、命令和报错一起贴出来。
