# 入门示例（可编译）

第 5 课的片段在这里是可编译、可运行的版本。只依赖已安装的 rc18 SDK 的公开头。

| 文件 | 依赖 | 你需要什么 |
|---|---|---|
| `shared_pool_demo.cpp` | `valley::ipc` | 无，单进程即可 |
| `cyclic_task_demo.cpp` | `valley::exec` | 无，单进程即可 |
| `workset_demo.cpp` | `valley::exec` | 带 `workset` 段的拓扑（`topology_workset.json`） |
| `shared_region_demo.cpp` | `valley::exec` | 带 `shared` 段的拓扑（`topology_shared.json`） |

`workset_demo` 和 `shared_region_demo` 用 `exec::Model::BOTH` 在同一个进程里起
supervisor + 客户端，所以**不需要**另外开 supervisor 窗口。

## 构建

```powershell
$SDK = 'D:\projects\valley-sdk\dist\valley-1.0.0-rc18-windows-x86_64'

cd docs\beginner\examples
cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK"
cmake --build build --config Release

# 动态库路径
$env:PATH = "$SDK\bin;$env:PATH"
```

Linux：

```bash
SDK=/path/to/valley-1.0.0-rc18-linux-x86_64
cmake -S . -B build -DCMAKE_PREFIX_PATH="$SDK"
cmake --build build
export LD_LIBRARY_PATH="$SDK/lib:$LD_LIBRARY_PATH"
```

> `shared_region_demo` 用到 rc18 新增的 `exec::create_shared` / `create_seqlock`；
> 用 rc17 包会编译不过，其余三个示例 rc17 就能编。

## 运行

```powershell
# 1. 共享状态（本地 Synchronized_pool）
.\build\Release\shared_pool_demo.exe
# 预期：value=42

# 2. 周期任务
.\build\Release\cyclic_task_demo.exe
# 预期：ticks 接近 20（10ms 周期 × 200ms），末尾打印统计

# 3. Workset：调度 + 执行
.\build\Release\workset_demo.exe topology_workset.json
# 预期：
#   act: first accepted=1 already=0, second accepted=0 already=1
#   plan_runs=3 act_runs=1

# 4. shared：Synchronized<T> + Seqlock<T>
.\build\Release\shared_region_demo.exe topology_shared.json
# 预期：mode=2 pose=(1.0, 2.0) read_ok=1
```

单配置生成器（Ninja/Make）把 `.\build\Release\` 换成 `.\build\`。

## 常见问题

| 现象 | 处理 |
|---|---|
| `initialize failed` | 拓扑路径不对；或同 application 的 supervisor 已在运行 |
| `another executor holds this workset` | 上一次进程没退干净；等它退出，或换 application 名 |
| `shared demo failed: ... already initialized` | 上一次的 shared 区域还在；等 supervisor 退出或换 application 名 |
| `attach demo topic failed` | 拓扑里 `/demo/imu` 的 subscriber 名单没有 `shared-client` |
| 缺 `ipc.dll` / `libipc.so` | 按上面设置 `PATH` / `LD_LIBRARY_PATH` |
| `register_task failed` | 拓扑里的 `tasks` 名字与代码里的 `"plan"` / `"act"` 不一致 |
