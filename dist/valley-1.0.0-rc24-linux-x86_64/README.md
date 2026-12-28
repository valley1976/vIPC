# Valley SDK

本包只包含 Valley 的二进制、公开头文件和 CMake 配置：

```text
bin/
lib/
include/
lib/cmake/
```

使用文档、示例和 benchmark 位于独立的 valley-sdk 仓库。

许可证：Valley 源码为专有版权；二进制库可用于非商业研究学习，详见
`LICENSE` 和 `THIRD_PARTY_NOTICES.md`。

shm 是内部静态库：包内不提供 shm 头文件、CMake 配置、导入库或运行时库。

ui 与 FTXUI 只服务于 workbench，同样不是 SDK 模块；包内只保留 UI 运行时库。

## 使用

```bash
cmake -S your-project -B build \
  -DCMAKE_PREFIX_PATH=/path/to/this/package
```

```cmake
find_package(ipc CONFIG REQUIRED)
target_link_libraries(your-target PRIVATE valley::ipc)
```
