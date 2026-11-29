# foxglove-messages 设计文档

版本：0.1.0  
目标：为 Foxglove messages C++ 库提供可编译、可安装、可被 `find_package` 引用的工程骨架；
第三方依赖由 Conan 2 管理；Protobuf、FlatBuffers、ROS 1、ROS 2 四条消息编码路径彼此隔离。

---

## 0. 设计上下文

### 0.1 背景与问题

Foxglove 生态使用 MCAP 作为记录与交换格式。MCAP 的 Schema 记录包含
`name`、`encoding`、`data`，Channel 另外带有 `message_encoding`；因此“消息定义”
不仅是 C++ 类型，还必须携带可写入 MCAP 的 schema 字节和正确的编码标识。

如果没有统一的消息库，常见做法是每个应用各自生成/维护消息类型，并直接依赖
`mcap`、Protobuf、FlatBuffers 或 ROS 运行时。这会带来几类重复问题：

- 同一份 schema 在不同应用里出现不同版本或不同生成参数；
- 每个应用都要重复处理 `schema()`、`message_encoding()`、序列化和 MCAP 注册；
- Protobuf/FlatBuffers/ROS 的依赖、编译选项和运行时被耦合进业务代码；
- 生成物、schema 字节和 CMake/Conan 配置难以复现；
- 安装给第三方后，`find_package`、依赖查找和平台差异需要重新踩坑。

本工程把“消息定义 → 离线生成物 → 四个 encoding C++ 库 → MCAP 适配层”收敛为
一个可安装的 C++17 工程，让应用只需要选择 encoding 并链接对应库。

本工程不是 Foxglove SDK 的替代品，也不是一个完整的消息注册中心；它是
**消息类型、编码边界和 MCAP 写入适配**的工程骨架。

### 0.2 系统边界

```text
schemas/{protobuf,flatbuffer,ros1,ros2}
        │  离线生成 / scripts/build.py 自动生成
        ▼
generated/ + generated/user/
        │  四个 encoding 静态库
        ▼
foxglove_messages_protobuf / _flatbuffer / _ros1 / _ros2
        │  编译期 T 或类型擦除 API
        ▼
foxglove::McapWriter (foxglove_mcap_adapter)
        │  PIMPL，隐藏 mcap
        ▼
mcap::McapWriter  ──►  .mcap
```

外部边界：

- 应用/工具通过 `find_package(foxglove_messages CONFIG)` 消费安装包；
- 应用只包含 `foxglove/mcap_adapter.hpp` 和所需 encoding 的 wrapper 头；
- CMake/Conan 不调用 protoc、flatc 或 ROS msg 生成器；
- 用户 schema 由构建脚本在 CMake 之前生成，生成物不提交；
- 内置 schema 字节和生成代码随仓库提交，保证无生成器也能构建。

### 0.3 设计目标

| 编号 | 目标 |
|---|---|
| G1 | 四条 encoding 路径彼此隔离，应用按需链接，不强迫引入不需要的运行时 |
| G2 | 提供统一的编译期消息契约：`schema()`、`message_encoding()`、`encode()` |
| G3 | 保留类型擦除写入路径，支持动态生成、插件或已编码字节流 |
| G4 | 可安装、可被 `find_package` 引用；Conan 2 管理依赖和选项 |
| G5 | 内置 schema 字节使用真实产物；CMake/Conan 构建期不做代码生成 |
| G6 | 用户可在 `schemas/<encoding>/` 扩展消息，构建脚本自动生成并并入对应库 |
| G7 | 支持 Windows MSVC 与 Linux/WSL GCC 构建、测试、安装和消费 |
| G8 | 依赖版本和可选编码由 lockfile/选项固定，构建可复现 |

### 0.4 非目标

| 编号 | 非目标 | 说明 |
|---|---|---|
| N1 | Foxglove 服务端/传输层 | 不实现 WebSocket、ROS bridge、MCAP 服务或录制调度 |
| N2 | 完整官方 schema 集合 | 当前内置 PointCloud 是骨架验证用简化 schema，生产需替换 |
| N3 | 通用 ROS 消息生成器 | ROS 自动生成只支持基础标量/字符串及数组；嵌套类型、`Header`、`time`、`duration` 不支持 |
| N4 | 稳定 C++ ABI / 插件 SDK | 默认静态库；`FOXGLOVE_MESSAGES_PIC` 支持链入 `.so`，完整共享库导出/ABI 仍未实现 |
| N5 | 完整 `conan create` 可分发包 | 当前 recipe 面向 `conan install`，对外分发走 CMake install/export |
| N6 | 编码转换器 | 不把 Protobuf 转成 FlatBuffers/ROS；MCAP 可以混合编码，但转换是上层职责 |
| N7 | 运行时 schema 反射/注册 | 不依赖 RTTI 推导 schema；名称和字节由消息类型显式提供 |

### 0.5 角色与典型场景

- **应用开发者**：在 C++ 应用中写 MCAP，选择一种或多种 encoding，链接对应库和
  适配层；不需要直接接触 mcap 头文件。
- **工具/CI 维护者**：用统一构建脚本做全量或裁剪构建、跑 CTest、安装后用独立
  consumer 验证 `find_package`。
- **消息扩展者**：把自定义 `.proto`/`.fbs`/`.msg` 放进 `schemas/<encoding>/`，
  由构建脚本生成 C++ 并编入对应 encoding 库；复杂类型走手写 wrapper。
- **第三方消费者**：通过 CMake 安装包接入，只链接需要的 encoding；Conan 侧当前
  作为构建依赖，完整可分发包是后续工作。
- **平台维护者**：在 Windows MSVC 和 Linux/WSL 上验证编译、测试、安装和消费。

### 0.6 约束与假设

约束：

- C++17；CMake ≥ 3.20；Conan 2；MSVC 2019+ 或 GCC 9+（已验证 MSVC 19.29 /
  GCC 9.4）。
- Protobuf 3.21.12、MCAP 2.1.1；FlatBuffers 25.9.23 仅在对应 option 开启时进入。
- ROS 1/2 路径不依赖 ROS 运行时，只使用 `.msg` 文本和自实现序列化。
- 内置 schema 字节随仓库提交；用户生成物在 `generated/user/`，不提交。
- 默认静态库；MSVC 使用 `/MD` 运行时；不承诺完全静态可执行文件。
- 一个进程内应只链接一份 MCAP 实现；插件/多 DSO 场景需要额外评估。

假设：

- 消息类型名称与 schema 名称一致，schema 字节是生成时的稳定产物；
- schema 在运行期不变；版本变化通过重新生成/重新编译处理；
- 消费方使用与库构建时兼容的编译器/STL/依赖版本；
- 内置 PointCloud 只用于骨架验证，真实 schema 替换时同步更新生成物和测试；
- 用户 ROS 消息以基础字段为主；复杂消息使用手写 wrapper 或后续扩展生成器。

### 0.7 设计驱动与关键取舍

优先级从高到低：

1. **可安装、可消费**：安装后 `find_package`、依赖查找和链接必须成立；
2. **编码隔离**：四个 encoding 独立库，避免为不用的运行时付费；
3. **可复现**：schema 字节、lockfile、生成参数固定；CMake/Conan 不做隐式生成；
4. **低集成成本**：统一契约 + 类型擦除，编译期和动态消息都能接入；
5. **跨平台**：Windows/Linux 同一套 CMake/Conan 流程；
6. **默认简单**：静态库优先，避免导出宏和 ABI 负担（理由见 8.1）；
7. **可扩展**：`schemas/` 自动生成 + `FOXGLOVE_MESSAGES_USER_DIR` 手写扩展。

关键取舍：

- 选择“内置真实 schema 字节 + 生成代码提交”，而不是运行时反射或构建期生成；
- 选择“四个独立库”，而不是一个包含所有 encoding 的超级库；
- 选择“静态库默认”，而不是共享库/插件 ABI；
- 选择“编译期契约 + 类型擦除双路径”，而不是只支持模板或只支持动态字节；
- 选择“基础 ROS 类型子集”，而不是在骨架阶段实现完整 ROS 生成器。

### 0.8 成功标准

- 全量四编码构建通过，裁剪到单一编码也能构建；
- `ctest` 通过，至少覆盖 schema/message encoding、payload、重复 topic、类型擦除；
- `cmake --install` 后独立 consumer 能 `find_package` 并写出 MCAP；
- Windows MSVC 与 WSL/Linux GCC 均可完成构建、测试、安装、消费；
- 用户 schema 放入对应 `schemas/<encoding>/` 后，构建脚本能生成并编入对应库；
- 文档明确扩展边界、已知限制、平台差异和静态库策略。

### 0.9 术语

| 术语 | 含义 |
|---|---|
| Schema | MCAP Schema 记录：`name` + schema encoding + schema bytes |
| Message encoding | Channel 的 `message_encoding`：`protobuf`、`flatbuffer`、`ros1`、`cdr` |
| Wrapper | 带 `schema()`、`message_encoding()`、`encode()` 的 C++ 消息类型 |
| 内置 schema | 随仓库提交、由开发期离线生成的 PointCloud 示例 |
| 用户 schema | 放在 `schemas/<encoding>/`、由 `scripts/build.py` 生成的扩展消息 |
| 类型擦除 | 通过 `Schema` + 字节指针写入，不要求编译期 `T` |
| 裁剪构建 | 只启用 Protobuf，或只启用部分 encoding 的构建 |

---

## 1. 对原始方案的改进

原始方案的整体分层是正确的，但在“MCAP 注册信息完整性、Conan/CMake 选项一致性、
静态库链接模型、安装后可用性”上有几处会导致工程不可用或难以维护。落地时做了以下调整：

### 1.1 `Schema` 增加 `name`

原始契约只有 `encoding/data/data_len`，但 MCAP 的 Schema 记录必须包含 `name`。
适配层不能从 RTTI 可靠地推导 MCAP 要求的资源名，因此在
`include/foxglove/schemas/schema.hpp` 中增加 `std::string_view name`：

```cpp
struct Schema {
  std::string_view name;       // 新增：MCAP schema.name
  std::string_view encoding;
  const std::uint8_t* data;
  std::size_t data_len;
};
```

这样 `register_topic<T>()` 只依赖 `T::schema()` 与 `T::message_encoding()`，不需要为
每种编码写特判。

### 1.2 Conan option 与 CMake option 强制对齐

如果只在 CMake 里声明 `FOXGLOVE_MESSAGES_WITH_FLATBUFFERS`，`conan install -o
with_flatbuffers=True` 不会自动把它变成 CMake 的 `ON`，最终会出现“Conan 装了
flatbuffers，但 CMake 不编译 flatbuffer 路径”的静默不一致。

`conanfile.py` 的 `generate()` 中显式把三个 option 写入 CMake cache：

```python
tc.cache_variables["FOXGLOVE_MESSAGES_WITH_FLATBUFFERS"] = "ON" if self.options.with_flatbuffers else "OFF"
```

`cache_variables` 会进入 Conan 生成的 configure preset 的 `cacheVariables`，每次
`cmake --preset <configure-preset>` 都以 `-D` 形式传入。因此同一个 build 目录在
`conan install` 切换 option 后重新 configure 时，旧的 CMake cache 不会把开关“粘”在
旧值上。若使用 `tc.variables`，生成的是不带 `FORCE` 的 `CACHE` 变量，旧值会获胜，
这是本项目特意避开的行为。

Conan 2 不允许同一个 generator 同时出现在 `generators` 属性和 `generate()` 中
（否则报 `CMakeDeps is declared in the generators attribute, but was instantiated...`）。
本工程让 `generate()` 成为唯一入口，并在其中显式运行 `CMakeDeps` 与 `CMakeToolchain`。
这是对“`generators` 为 CMakeDeps 与 CMakeToolchain”这一要求的实现方式调整：
生成器仍然是这两个，只是通过 `generate()` 实例化，以便注入 option 映射。

### 1.3 适配层 PIMPL，公开头文件不泄漏 MCAP

`src/mcap_adapter.hpp` 只包含标准库和 `foxglove/schemas/schema.hpp`；
`mcap::McapWriter`、channel/schema 缓存全部放在 `src/mcap_adapter.cpp` 的
`McapWriter::Impl` 中。这样：

- 使用 `McapWriter` 的消费方不需要 MCAP 的 include 路径；
- MCAP 的 `MCAP_IMPLEMENTATION` 只在一个 TU 中展开；
- 更换 MCAP 版本时公开 ABI 不受影响。

### 1.4 `MCAP_IMPLEMENTATION` 只在一个 TU 中定义

`src/mcap_adapter.cpp` 顶部、任何 mcap 头文件之前定义 `MCAP_IMPLEMENTATION`。
测试和示例包含 `<mcap/reader.hpp>` 时不再重复定义它，而是链接
`foxglove_mcap_adapter`，由该静态库提供 reader/writer 符号。

这避免了两个常见问题：

- 多个 TU 定义 `MCAP_IMPLEMENTATION` 导致重复符号；
- 测试自己实现 reader、适配层又实现 writer，导致 ODR/链接冲突。

### 1.5 静态库下清空 `MCAP_PUBLIC`

MCAP 的 `visibility.hpp` 在 `MCAP_IMPLEMENTATION` TU 上展开为
`__declspec(dllexport)`，其他 TU 上展开为 `__declspec(dllimport)`。本工程只构建
静态库，这会触发 MSVC `LNK4217`。CMake 中对适配层 PUBLIC 定义：

```cmake
target_compile_definitions(foxglove_mcap_adapter PUBLIC MCAP_PUBLIC=)
```

让所有 MCAP 包含点处于同一静态链接模型。若未来把 MCAP 改为共享库，需要移除该定义。

### 1.6 适配层头文件的 build-tree 镜像

`src/mcap_adapter.hpp` 是公开头文件，但源文件树把它放在 `src/`。为了让构建树和安装树
使用完全相同的 include 拼写 `<foxglove/mcap_adapter.hpp>`，CMake 在配置期用
`configure_file(... COPYONLY)` 把它镜像到 `${CMAKE_BINARY_DIR}/include/foxglove/`；
安装时再安装到 `${CMAKE_INSTALL_INCLUDEDIR}/foxglove/`。这样不会把整个 `src/`
暴露为公开 include 目录。

### 1.7 每种编码使用独立命名空间

四个 `PointCloud` 类不能在同一 TU 中以同名类共存。工程使用：

```
foxglove::schemas::protobuf::PointCloud
foxglove::schemas::flatbuffer::PointCloud
foxglove::schemas::ros1::PointCloud
foxglove::schemas::ros2::PointCloud
```

示例和测试因此可以同时包含四种头文件，演示适配层对 `message_encoding` 的透明分派。

### 1.8 安装包使用 `foxglove::` 命名空间与版本文件

- 导出目标统一加 `foxglove::` 命名空间，和构建树 alias 一致；
- 提供 `foxglove_messagesConfigVersion.cmake`，支持版本化 `find_package`；
- 提供 `foxglove_messages` umbrella target，链接适配层与所有已启用的编码库；
- 适配层 `PRIVATE` 链接 `mcap::mcap`，但静态库导出后仍会以
  `$<LINK_ONLY:mcap::mcap>` 出现在 `INTERFACE_LINK_LIBRARIES` 中，因此安装配置必须
  `find_dependency(mcap)`，否则消费方在生成阶段报 target 不存在。

### 1.9 Protobuf 包名大小写兼容

Conan CMakeDeps 生成 `protobuf-config.cmake`，CMake 内置模块叫 `FindProtobuf.cmake`
并设置 `Protobuf_FOUND`。安装配置中先临时打开
`CMAKE_FIND_PACKAGE_PREFER_CONFIG` 再 `find_dependency(Protobuf)`，保证：

- Conan 消费方优先解析到 Conan 的 protobuf config；
- 系统只有 `FindProtobuf` 模块时仍能回退成功；
- 不会因为 `protobuf_FOUND` / `Protobuf_FOUND` 大小写差异误判失败。

主 `CMakeLists.txt` 同样先尝试 `find_package(protobuf QUIET)`，失败后回退到
`find_package(Protobuf REQUIRED)`。

### 1.10 schema 字节用真实产物而不是占位数组

工程使用开发期的 protoc 3.21.12 / flatc 25.9.23 生成真实 schema 产物：

- Protobuf：每个官方消息对应一个 `FileDescriptorSet`；
- FlatBuffers：每个 root type 对应一个 `.bfbs`；
- ROS 1/2：使用官方 `.msg` 文本和依赖段。

生成物按 encoding 存放在 `generated/official/{protobuf,flatbuffer,ros1,ros2}/`，
schema 与 encode 逻辑分离；测试检查 schema 非空、编码字符串和依赖段格式。

### 1.11 显式 `/EHsc`

Conan 生成的 MSVC 工程在本机没有默认启用异常展开，导致适配层和示例出现
`C4530`。`CMakeLists.txt` 中对 MSVC 显式加 `/EHsc`，异常错误路径才能正确析构。

### 1.12 锁文件包含全部可选依赖

`conan.lock` 用“全部 option 打开”的图生成：

```
conan lock create conanfile.py --lockfile=conan.lock \
  -o with_flatbuffers=True -o with_ros1=True -o with_ros2=True \
  -s compiler.cppstd=17
```

锁文件只记录 recipe revision，不记录 settings/options，因此同一份 lockfile 可以服务
Release/Debug 等不同配置；但它必须包含所有可能出现的 recipe，否则在
`-o with_flatbuffers=True` 安装时会因 flatbuffers 不在锁文件中而失败。
如果只用默认 option 重新生成 lockfile，再执行全开启安装就会失败。

---

## 2. 分层与数据流

```
schemas/official/sdk-v0.31.0/{proto/foxglove,flatbuffer,ros1,ros2}
        │  protoc / flatc / ROS generator（开发期离线）
        ▼
generated/official/{protobuf,flatbuffer,ros1,ros2}/
        │  四个 encoding 库
        ▼
include/foxglove/schemas/schema.hpp + foxglove::schemas::{protobuf,flatbuffer,ros1,ros2}
        │
        ▼
src/mcap_adapter.{hpp,cpp}             McapWriter：register_topic / write
        │
        ▼
mcap::McapWriter（只在 .cpp 中出现）
```

一次写入的调用链：

```
McapWriter::register_topic<T>(topic)
  ├── T::schema()              -> name / encoding / data / data_len
  ├── T::message_encoding()    -> protobuf / flatbuffer / ros1 / cdr
  ├── mcap::McapWriter::addSchema(...)
  └── mcap::McapWriter::addChannel(...)   // 缓存 topic -> channel id

McapWriter::write<T>(topic, msg, log_time)
  ├── msg.encode(nullptr, 0, &required)    // 查询所需长度
  ├── 复用适配层 scratch buffer
  ├── msg.encode(buffer, size, &written)
  └── mcap::McapWriter::write(Message{channelId, logTime, data, dataSize})
```

适配层不解析 schema、不切换编码分支；编码差异完全封装在四个消息类型中。

---

## 3. 目录结构

```
foxglove-messages/
├── CMakeLists.txt
├── conanfile.py
├── conan.lock
├── cmake/
│   └── FoxgloveMessagesConfig.cmake.in
├── include/foxglove/schemas/
│   └── schema.hpp                     # Schema + 编码常量
├── generated/
│   ├── official/
│   │   ├── protobuf/{cpp,include,src,desc}/   # 官方 48 个消息
│   │   ├── flatbuffer/{include,src,bfbs}/     # 官方 49 个 root
│   │   ├── ros1/{include,src}/                # 官方 43 + 标准类型
│   │   └── ros2/{include,src}/                # 官方 43 + 标准类型
│   └── user/                          # 用户扩展生成物（ignored）
├── schemas/
│   ├── official/sdk-v0.31.0/          # 固定官方 .proto/.fbs/.msg + LICENSE
│   ├── protobuf/                      # 可选用户 .proto
│   ├── flatbuffer/                    # 可选用户 .fbs
│   ├── ros1/<pkg>/                    # 可选用户 .msg
│   └── ros2/<pkg>/                    # 可选用户 .msg
├── src/
│   ├── mcap_adapter.hpp
│   └── mcap_adapter.cpp
├── examples/write_all_encodings.cpp
├── examples/custom_message/            # 可复制的用户消息样例（protobuf）
├── scripts/build.py                    # 通用 Conan/CMake/CTest 构建脚本
├── scripts/generate_official_messages.py      # 官方 proto/flatbuffer
├── scripts/generate_official_ros_messages.py  # 官方 ROS 1/2
├── scripts/generate_user_messages.py   # 用户 schema 生成器
├── tests/roundtrip_test.cpp             # 四编码 MCAP registry
├── tests/official_messages_test.cpp     # 官方 proto/flat/ROS smoke
├── tests/official_ros_test.cpp          # ROS schema/序列化契约
├── docs/design.md
└── docs/extending-messages.md          # 用户消息扩展指南
```

---

## 4. MCAP 注册表契约

严格使用 MCAP registry 的字符串：

| 编码 | `schema.encoding` | `channel.message_encoding` | `schema.data` | `schema.name` 示例 |
|---|---|---|---|---|
| Protobuf | `protobuf` | `protobuf` | `FileDescriptorSet` 字节 | `foxglove.PointCloud` |
| FlatBuffers | `flatbuffer` | `flatbuffer` | `.bfbs` 二进制 schema | `foxglove.PointCloud` |
| ROS 1 | `ros1msg` | `ros1` | UTF-8 拼接 `.msg` 文本 | `foxglove_msgs/PointCloud` |
| ROS 2 | `ros2msg` | `cdr` | UTF-8 ROS 2 `.msg` 文本 | `foxglove_msgs/msg/PointCloud` |
| ROS 2（可选） | `ros2idl` | `cdr` | `.idl` 文本 | 预留，未实现 |

FlatBuffers 的 `schema.data` 必须是 `flatc -b --schema` 生成的 `.bfbs`，不能用 `.fbs`
源码文本替代。官方 `.bfbs` 用 flatc 25.9.23 生成；其 reflection Object 的 fully
qualified name 与 `schema.name` 一致。

ROS 1/2 的 schema 文本包含依赖定义，依赖段使用 80 个 `=` 和
`MSG: pkg/Type` 分隔（Foxglove 约定）。标准 `geometry_msgs` /
`builtin_interfaces` 定义也包含在内，确保 MCAP 消费方可以解析嵌套字段。

---

## 5. 公开 API

### 5.1 Schema

```cpp
namespace foxglove {
struct Schema {
  std::string_view name;
  std::string_view encoding;
  const std::uint8_t* data;
  std::size_t data_len;
};
}
```

`data` 指向编译期静态数组，`schema()` 不做运行时分配。

### 5.2 消息类型

每种编码暴露同一组接口：

```cpp
class PointCloud {
public:
  std::string frame_id;
  std::uint32_t width = 0;
  std::uint32_t height = 0;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};
```

`encode()` 的缓冲契约：

- `ptr == nullptr` 或 `len < needed`：把所需长度写入 `encoded_len`，返回 `false`；
- 缓冲区足够：写入消息，`encoded_len = 实际写入长度`，返回 `true`；
- 这样适配层可以两遍编码，复用同一个 scratch buffer。

### 5.3 McapWriter

```cpp
class McapWriter {
public:
  explicit McapWriter(const std::string& path);
  ~McapWriter();

  template <typename T>
  void register_topic(const std::string& topic);

  template <typename T>
  void write(const std::string& topic, const T& msg, std::uint64_t log_time);

  // 类型擦除扩展 API：动态/运行时消息，不需要 C++ 消息类。
  void register_topic(const std::string& topic, const Schema& schema,
                      std::string_view message_encoding);
  void write(const std::string& topic, const std::uint8_t* data, std::size_t len,
             std::uint64_t log_time);

  void close();
};
```

- 重复 `register_topic` 同一 schema/encoding 是幂等的；同一 topic 换类型、schema 或
  message encoding 会抛 `std::runtime_error`，避免写出 channel 元数据与载荷不一致的文件；
- 同一 `(name, encoding)` schema 只注册一次；
- 类型擦除 API 让运行时消息（DynamicMessage、运行时 IDL、插件）也能注册，schema
  与 payload 指针只需在调用期间有效；
- 未注册 topic 写入、编码失败、MCAP 写入失败都会抛 `std::runtime_error`；
- 实例非线程安全，跨线程共享需要外部同步；
- 析构时自动 `close()`，但错误会被吞掉；需要感知错误时应显式 `close()`。

### 5.4 SchemaRegistry

`include/foxglove/schemas/schema_registry.hpp` 提供 header-only 的 schema 注册表：

```cpp
class SchemaRegistry {
public:
  const Schema& add(const Schema& schema);
  const Schema* find(std::string_view name, std::string_view encoding) const noexcept;
  std::vector<Schema> all() const;
  std::size_t size() const noexcept;
};
```

- 注册表拥有 name/encoding/data 的副本，适合动态 schema；
- key 为 `(name, encoding)`；相同 key 不同 bytes 抛 `std::runtime_error`，
  避免静默覆盖已被 channel 引用的 schema；
- `find()`/`all()` 返回的 view 在 registry 存活期间有效。

### 5.5 McapReader

`mcap_adapter.hpp` 同时提供 type-erased reader：

```cpp
struct SchemaInfo { std::uint16_t id; std::string name, encoding;
                    std::vector<std::uint8_t> data; };
struct ChannelInfo { std::uint16_t id, schema_id; std::string topic, message_encoding; };
struct MessageInfo { std::uint16_t channel_id; std::uint64_t log_time, publish_time;
                     std::uint32_t sequence; std::vector<std::uint8_t> data; };

class McapReader {
public:
  explicit McapReader(const std::string& path);
  const std::vector<SchemaInfo>& schemas() const noexcept;
  const std::vector<ChannelInfo>& channels() const noexcept;
  const std::vector<MessageInfo>& messages() const noexcept;
  const SchemaInfo* find_schema(std::string_view name, std::string_view encoding) const noexcept;
  const ChannelInfo* find_channel(std::string_view topic) const noexcept;
};
```

- 构造时 eagerly 读取 summary 和全部 message，适合工具/测试；
- 需要低内存处理时使用 `McapStreamReader`：
  ```cpp
  foxglove::McapStreamReader reader(path);
  reader.for_each_message([](const foxglove::MessageInfo& message) {
    // 使用 message；返回 false 可提前停止
    return true;
  });
  ```
  - 只预加载 schema/channel 元数据；
  - 单遍读取，`for_each_message()` 第二次调用抛错；
  - callback 参数只在调用期间有效；
- 不包含 mcap 头文件；实现仍由 `foxglove_mcap_adapter` 的唯一 MCAP TU 提供；
- 不解析具体 encoding payload，只提供 schema/channel 元数据和原始字节。

---

## 6. 四种编码的实现细节

### 6.1 Protobuf

- 官方 48 个 `.proto` 由 protoc 生成 `.pb.cc/.pb.h`；
- 每个 message 生成一个薄 wrapper，`message()` 返回 `foxglove_pb::*` 生成类型；
- schema 使用该文件对应的 `FileDescriptorSet`（含 import），`schema.name` 为
  `foxglove.*`；
- 公开 wrapper 会包含 protoc 生成头；只有链接 `foxglove_messages_protobuf` 的
  消费方需要 Protobuf 运行库。

### 6.2 FlatBuffers

- 官方 51 个 `.fbs` 由 flatc `--gen-object-api` 生成头文件；
- 49 个 root table 生成薄 wrapper，`message()` 返回 `foxglove_fb::*T` 或 table 类型；
- schema 使用 flatc `-b --schema` 生成的 `.bfbs`，`schema.name` 为 `foxglove.*`；
- `flatbuffers::flatbuffers` 只通过 `foxglove_messages_flatbuffer` 的 PUBLIC 依赖传播。

### 6.3 ROS 1

- 官方 43 个 `.msg` + 标准类型（`geometry_msgs`、`Time`、`Duration`）生成结构化类；
- schema 文本包含 dependencies，按 Foxglove 约定使用 80 字符 `=` + `MSG: pkg/Type`
  分隔；
- encode 为 ROS 1 小端序列化：string/array 使用 `uint32` 长度，时间/时长为两个
  32-bit 字段；不依赖任何 ROS 1 运行时头文件；
- constants 作为 `static constexpr` 暴露。

### 6.4 ROS 2

- 官方 43 个 `.msg` + `builtin_interfaces`/`geometry_msgs` 标准类型生成结构化类；
- schema 文本为 `ros2msg` + 依赖段，`schema.name` 为 `package/msg/Type`；
- encode 为 XCDR1 小端流 + RTPS SerializedPayload 封装头：
  - 4 字节封装头 `00 01 00 00`（CDR_LE）；
  - body 按类型对齐（1/2/4/8），array 长度 4 字节；
  - string 长度包含结尾 NUL；
- 不依赖 ROS 2、rmw、Fast DDS 或任何 IDL 生成器。

XCDR2 需要不同的 representation identifier，且对 appendable/optional 成员需要
DHEADER/delimiter；当前只实现 ROS 2 `cdr` 消息编码对应的 XCDR1 路径，XCDR2
作为 TODO 保留。

---

## 7. 依赖隔离

| 消费方链接 | 获得的依赖 | 不获得的依赖 |
|---|---|---|
| `foxglove::foxglove_messages_protobuf` | Protobuf runtime | FlatBuffers、ROS 1/2、MCAP |
| `foxglove::foxglove_messages_flatbuffer` | FlatBuffers runtime | Protobuf、ROS 1/2、MCAP |
| `foxglove::foxglove_messages_ros1` | C++ 标准库 | 任何 ROS 运行时 |
| `foxglove::foxglove_messages_ros2` | C++ 标准库 | 任何 ROS 运行时 |
| `foxglove::foxglove_mcap_adapter` | 已启用的消息库 + MCAP（header-only） | 按 option 裁剪 |
| `foxglove::foxglove_messages` | 以上全部 | — |

CMake 实现：

- 消息库的 `target_link_libraries(... PUBLIC <runtime>)`；
- 适配层 `PUBLIC` 链接消息库，`PRIVATE` 链接 `mcap::mcap`；
- 只有 `with_flatbuffers=True` 才 `find_package(flatbuffers)` 并创建 flatbuffer target；
- ROS 1/2 target 不链接任何第三方运行时。

注意：安装后的 `foxglove_messagesConfig.cmake` 总是 `find_dependency(mcap)`，因为适配层
是包的一部分；这与“Protobuf 消费方不被迫引入 FlatBuffers/ROS”不冲突，MCAP 本身不是
编码运行时。FlatBuffers 的 `find_dependency` 只在构建时开启该编码才出现。

---

## 8. CMake 目标与安装

目标：

```
foxglove_messages_headers      INTERFACE  公共 include 布局 + C++17
foxglove_messages_protobuf     STATIC     PUBLIC protobuf::libprotobuf + 官方/用户 protobuf
foxglove_messages_flatbuffer   STATIC     PUBLIC flatbuffers::flatbuffers + 官方/用户 flatbuffer
foxglove_messages_ros1         STATIC     no runtime + 官方/用户 ros1
foxglove_messages_ros2         STATIC     no runtime + 官方/用户 ros2
foxglove_mcap_adapter          STATIC     PUBLIC 消息库, PRIVATE mcap::mcap
foxglove_messages              INTERFACE  -> 适配层（含四个 encoding 库）
```

所有目标都使用：

```cmake
$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
```

每个 encoding 目标再追加自己的 `generated/official/<encoding>/include`。
`foxglove_messages_headers` 是给用户消息库使用的 INTERFACE target，只传播 include
布局和 C++17，不链接任何运行时。`FOXGLOVE_MESSAGES_USER_DIR` 非空时，父工程在
`install(EXPORT)` 之前 `add_subdirectory` 用户目录，因此用户目标可以加入
`foxglove_messagesTargets` 并随包导出。

安装内容：

```
include/foxglove/schemas/*.hpp
include/foxglove/mcap_adapter.hpp
lib/libfoxglove_*.lib|.a
lib/cmake/foxglove_messages/foxglove_messagesConfig.cmake
lib/cmake/foxglove_messages/foxglove_messagesConfigVersion.cmake
lib/cmake/foxglove_messages/foxglove_messagesTargets.cmake
```

安装配置的依赖查找顺序：

1. `find_dependency(Protobuf)`（临时 prefer config，兼容 Conan/系统两种包名）；
2. `find_dependency(mcap)`（静态库 link-only 依赖）；
3. 仅当构建时 `with_flatbuffers=ON` 才 `find_dependency(flatbuffers)`；
4. `include(foxglove_messagesTargets.cmake)`；
5. 设置 `foxglove_messages_{headers,protobuf,flatbuffer,ros1,ros2,adapter}_FOUND`，
   未构建的 encoding component 标记为不可用；
6. `check_required_components(foxglove_messages)`；缺失 component 会让
   `find_package(... COMPONENTS ...)` 失败。

### 8.1 为什么默认使用静态库

当前四个 encoding 库和适配层都用 `STATIC`。这不是“静态一定优于共享”，而是
针对本工程目标做出的默认选择：项目要提供**可安装、可复用、跨平台**的 C++ 消息
库，但不承诺稳定的 C++ 二进制 ABI，也不以插件热更新为主要场景。

核心收益：

1. **隐藏实现和第三方依赖**：适配层通过 PIMPL 隐藏 MCAP（1.3），
   `MCAP_IMPLEMENTATION` 只在一个 TU 中定义（1.4），并用
   `MCAP_PUBLIC=` 适配静态链接（1.5）。消费者只包含
   `foxglove/mcap_adapter.hpp`，不需要 mcap 头文件、DLL/SO 或导出宏。
2. **避免 C++ 导出/ABI 负担**：四个库包含 Protobuf 生成代码、FlatBuffers
   object API、用户 schema wrapper 和 STL 类型。共享库需要为每个生成类型设计
   `__declspec(dllexport/dllimport)` 或 ELF visibility，并保证编译器、STL、
   Protobuf/FlatBuffers ABI 一致；静态库把这些复杂度消掉，消费者重新编译即可。
3. **部署和 CI 简单**：Windows 不需要额外 DLL 搜索路径；Linux/WSL 不需要
   RPATH 或 `LD_LIBRARY_PATH`；安装后 `find_package(... CONFIG)` 直接链接。
4. **按 encoding 和对象裁剪**：应用只链接需要的 encoding 库；静态归档按
   `.o`/`.obj` 抽取，未引用的 wrapper 通常不会被拉入最终产物。只用一个编码时
   不需要为另外三个编码付出运行时代价。
5. **版本一致**：应用和库必须一起重新链接，避免加载到旧版 `.so`/`.dll`，或
   MCAP/Protobuf 运行库版本与头文件不一致。
6. **单一 MCAP 实现**：一个最终二进制只放一份 MCAP 实现，避免跨模块重复全局
   状态；这是当前单可执行文件/工具型消费方式最省心的模型。

代价和边界：

- **二进制重复**：多个可执行文件或插件各自静态链接时会各带一份代码，不能像
  共享库那样在进程/系统内复用。
- **升级需要重新链接**：不能只替换 `.dll`/`.so` 做热更新。
- **插件/多 DSO 场景不理想**：应用和插件各自静态链接一份 MCAP/Protobuf 时，
  可能出现重复 descriptor 注册、两套全局状态、跨模块分配/释放风险。此类场景
  应改为共享库，或保证整个进程只链接一份实现。
- **PIC 选项**：`FOXGLOVE_MESSAGES_PIC=ON`（或 `scripts/build.py --pic`）
  会给静态库加 `POSITION_INDEPENDENT_CODE`，便于链入 Linux `.so` 插件；默认关闭，
  避免无插件需求时增加开销。完整共享库的导出宏/ABI 仍未实现。
- **静态库不等于完全静态可执行文件**：系统 libc/libstdc++ 以及 Windows VC
  runtime 仍可能是动态的；Conan 当前使用 `/MD` 运行时。
- **性能不是无条件收益**：省掉 PLT/GOT 间接跳转和动态加载查找，但跨 TU 内联
  仍需 LTO/IPO；当前没有默认开启 LTO，静态库不作为主要性能理由。

何时改用共享库：

- 需要插件系统在进程内共享唯一一份消息/MCAP 实现；
- 大型 SDK 被多个应用共享，希望减少磁盘和内存；
- 需要稳定 ABI、独立升级或热更新；
- 多个共享库之间需要共享同一份 Protobuf/MCAP 全局状态。

如果后续需要共享库，不能只把 `STATIC` 改成 `SHARED`：还需要增加导出头/宏、
为 `McapWriter` 和生成的 wrapper 标注导出、正确设置 `MCAP_PUBLIC`，并明确
Protobuf/FlatBuffers 是共享还是单份静态链接。当前默认保持静态，是为了先稳定
“可安装 + 四编码 + 跨平台编译”的主路径。

---

## 9. Conan 2 流程

`conanfile.py`：

- `settings = os/arch/compiler/build_type`；
- `options`：`with_flatbuffers`、`with_ros1`、`with_ros2`，默认全 `False`；
- 基础 requires：`protobuf/3.21.12`、`mcap/2.1.1`；
- `with_flatbuffers` 时追加 `flatbuffers/25.9.23`；
- ROS 1/2 不追加任何包；
- `layout()` 调用 `cmake_layout(self)`；
- `validate()` 用 `check_min_cppstd(self, 17)` 提前给出清晰错误；Conan 自动探测的
  Windows profile 可能是 `cppstd=14`，而 `mcap/2.1.1` 要求 C++17，因此命令中应带
  `-s compiler.cppstd=17`（或一次性更新 default profile）；
- `generate()` 运行 `CMakeDeps` + `CMakeToolchain`，并用 `cache_variables` 把三个
  option 映射到 CMake cache。

版本选择说明：

- `protobuf/3.21.12` 是 Conan Center 仍可用、与本机缓存匹配的 3.x 版本；Conan 会提示
  3.x 已停止维护，升级到 4.x/5.x 需要同步重生成 descriptor set 并验证 ABI；
- `mcap/2.1.1` 是 header-only；`MCAP_IMPLEMENTATION` 由适配层唯一 TU 展开；
- `flatbuffers/25.9.23` 仅在 flatbuffer 路径启用时进入图。

本 recipe 目前是“依赖解析 + CMake 构建”的开发者 recipe，不是完整的
`conan create` 可分发包：`package_info()` 的 component 映射需要和 CMake 安装导出保持
一致，属于后续工作。当前对外分发走 `cmake --install` + `foxglove_messagesConfig.cmake`。

---

## 10. 生成物策略与替换步骤

所有生成在开发期离线完成，CMake/Conan 构建期不调用 protoc、flatc 或 ROS msg 生成器。

官方快照的 Protobuf/FlatBuffers/ROS 1/2 生成物位于 `generated/official/`，
由 [scripts/generate_official_messages.py](../scripts/generate_official_messages.py)
和 [scripts/generate_official_ros_messages.py](../scripts/generate_official_ros_messages.py)
生成并提交；它们编译进四个 encoding 库。旧的最小 PointCloud stand-in 已移除，
用户的 protobuf/flatbuffer/ROS 扩展生成物继续走 `generated/user/`。

### 10.1 官方生成物

```bash
python scripts/generate_official_messages.py \
  --official schemas/official/sdk-v0.31.0
python scripts/generate_official_ros_messages.py \
  --official schemas/official/sdk-v0.31.0
```

生成到 `generated/official/{protobuf,flatbuffer,ros1,ros2}/`，然后提交。正常
CMake 构建不运行这些命令。

### 10.2 更新官方快照

1. 更新 `schemas/official/sdk-v0.31.0` 内容和 `LICENSE`；
2. 更新本文件与 `docs/official-schema-inventory.md` 的 tag/commit；
3. 运行两个生成器；
4. 重新构建并跑 `official_messages_test` / `official_ros_test` / `roundtrip_test`；
5. 检查 MCAP schema、编码字符串和 payload 回归。

### 10.3 用户扩展

用户定义放在 `schemas/{protobuf,flatbuffer,ros1,ros2}/`，由
`scripts/generate_user_messages.py` 生成到 `generated/user/`，不修改官方快照。

### 10.4 裁剪单一编码

- 只要 Protobuf：Conan 全部 option 保持默认 `False`；CMake 三个 `FOXGLOVE_MESSAGES_WITH_*`
  保持 `OFF`。只构建 `foxglove_messages_protobuf` + 适配层。
- 只要 FlatBuffers：`-o with_flatbuffers=True`，其余 False；CMake 对应开关 ON。
- 只要 ROS 1/2：对应 option True，其余 False；不会引入任何 ROS 包。
- 不需要适配层时可单独链接某个消息库；适配层是可选的 umbrella。

---

## 11. 测试

`tests/roundtrip_test.cpp`：

1. 用 `foxglove::McapWriter` 为每个启用编码写 3 条官方消息到同一个 MCAP；
2. 通过类型擦除 API 注册一个“用户消息” topic 并写 3 条原始载荷，验证扩展路径；
3. 检查编码契约：size query 返回 false、所需长度正确、undersized buffer 被拒绝；
4. 用 `mcap::McapReader` 打开文件并 `readSummary(AllowFallbackScan)`；
5. 断言 channel 数、`channel.messageEncoding`、`schema.encoding`、`schema.name`、
   schema data 非空、`statistics().channelMessageCounts`；
6. 检查同一 topic 换 schema 会抛错、null payload + 非零长度会抛错；
7. 逐条迭代消息，检查每种编码的载荷头：
   - protobuf：frame_id 字段 tag `0x12`（field 2, wire type 2）；
   - flatbuffer：root uoffset 在范围内；
   - ros1：time 之后的 frame_id uint32 长度前缀；
   - ros2：`00 01 00 00` 封装头；
8. 删除临时 MCAP；失败时保留文件便于排查。

`tests/official_messages_test.cpp` 检查官方 Protobuf/FlatBuffers/ROS 的 schema 名、
编码字符串和 encode 契约；`tests/official_ros_test.cpp` 额外检查 ROS 1/2
schema 依赖段、`Color`/`Pose` 的精确字节和嵌套序列化。
`tests/sdk_api_test.cpp` 检查 `SchemaRegistry` 和 `McapReader` 的注册/查找/
重复 schema 拒绝，以及四编码官方消息的 MCAP metadata/payload 读回；同时验证
`McapStreamReader` 的单遍回调和提前停止。
`tests/official_manifest_test.cpp` 从每个 encoding 的 generated manifest 遍历
全部官方类型，断言数量（48/49/43/43）、编码字符串、非空 schema 和唯一
`(name, encoding)` key。
`tests/official_schema_mcap_test.cpp` 把全部 183 个 schema 通过 type-erased
writer 写入一个 MCAP，再用 `McapReader` 校验 schema/channel/message 数量与
schema 查找。

测试不定义 `MCAP_IMPLEMENTATION`，reader 实现来自 `foxglove_mcap_adapter`。

---

## 12. 构建与验证

### Linux / 单配置生成器

通用脚本（推荐先用它验证）：

```bash
python scripts/build.py --all                 # 四编码 + tests/examples
python scripts/build.py --examples --run-examples
python scripts/build.py --user-dir ../my_messages
```

`scripts/build.py` 会在 CMake 之前运行
`scripts/generate_user_messages.py`：`schemas/{protobuf,flatbuffer,ros1,ros2}`
下的用户定义会生成到 `generated/user/<encoding>/`，并直接并入对应的
`foxglove_messages_protobuf/flatbuffer/ros1/ros2` 库；不再创建 per-file 库。
存在 FlatBuffers/ROS 用户文件时脚本会自动启用对应开关。手工 CMake 命令不会运行
生成器；需要先执行 `python scripts/build.py` 或单独运行
`scripts/generate_user_messages.py`。

手工命令：

```bash
conan lock create conanfile.py --lockfile=conan.lock \
  -o '&:with_flatbuffers=True' -o '&:with_ros1=True' -o '&:with_ros2=True' \
  -s compiler.cppstd=17
conan install conanfile.py --lockfile=conan.lock --build=missing \
  -o '&:with_flatbuffers=True' -o '&:with_ros1=True' -o '&:with_ros2=True' \
  -s compiler.cppstd=17
cmake --preset conan-release -DFOXGLOVE_MESSAGES_BUILD_TESTS=ON \
  -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON
cmake --build --preset conan-release
ctest --preset conan-release --output-on-failure
```

> `-s compiler.cppstd=17` 是必需的：mcap 的 recipe 在 `cppstd=14` 时直接判为
> invalid。若 profile 已经设置 `compiler.cppstd=17`，可以省略。

### WSL 2 / Ubuntu 20.04 (Linux 验证)

WSL 2 Ubuntu 20.04、GCC 9.4、CMake 3.30、Ninja、Python 3.8、Conan 2.26.1 下
已验证：

```bash
sudo apt update
sudo apt install -y build-essential cmake ninja-build python3-pip
python3 -m pip install --user 'conan==2.26.1'
export PATH="$HOME/.local/bin:$PATH"
conan profile detect --force
cd /mnt/d/projects/valley-sdk/foxglove-messages
python3 scripts/build.py --all
```

验证内容：四个 encoding 库全部编译（含用户 schema 自动生成）、`ctest` 通过；
`cmake --install` 后独立 consumer 通过 `find_package(... CONFIG)` 链接四个 encoding
库并成功写出包含四种用户消息的 MCAP。`/mnt/d` 可编译，原生 Linux 文件系统更快；
`protoc`/`flatc` 优先从 PATH，缺失时从 Conan cache 查找。

### Windows / Visual Studio 多配置

Conan 生成的是 `conan-default` 配置预设和 `conan-release` 构建/测试预设：

```powershell
cmake --preset conan-default -DFOXGLOVE_MESSAGES_BUILD_TESTS=ON `
  -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON
cmake --build --preset conan-release
ctest --preset conan-release --output-on-failure
```

`conan-release` 在 Windows 多配置下不是 configure preset，直接执行
`cmake --preset conan-release` 会报找不到预设；这是 Conan CMakeToolchain 的生成规则，
不是本工程配置错误。

### flatbuffers target 名核验

```bash
grep -R "add_library(flatbuffers::" build/generators/flatbuffers*.cmake
grep -R "flatbuffers::flatbuffers" build/generators/flatbuffers-config.cmake
```

本机 Conan Center 版本导出 `flatbuffers::flatbuffers`。若其他打包方式导出名不同，
修改 `CMakeLists.txt` 中两处引用并保留 TODO。

### 验证记录

- Windows 10、CMake 3.31.2、Conan 2.26.1、Visual Studio 2019（MSVC 19.29）：
  - 重新用 `-s compiler.version=192 -s compiler.cppstd=17` 生成 lockfile，并执行
    全编码 `conan install --build=missing`；flatbuffers 25.9.23 的
    Release/192/cppstd17 包在验证过程中由源码构建成功；
  - Protobuf / FlatBuffers / ROS 1 / ROS 2 四编码构建 + `ctest` 通过；
  - 仅 Protobuf 的裁剪构建 + `ctest` 通过，示例只写 protobuf channel；
  - `cmake --install` 后，独立 consumer 通过 `find_package(foxglove_messages CONFIG)`
    链接 `foxglove::foxglove_messages` 并成功写出 MCAP；无 FlatBuffers 的安装配置也能
    被 consumer 正常解析；
  - 验证过程中发现的 `C4530`、`LNK4217`、`protobuf_FOUND` 大小写、stale CMake cache
    问题均已修复。
- WSL 2 / Ubuntu 20.04、GCC 9.4、CMake 3.30、Ninja、Python 3.8、Conan 2.26.1：
  - `python3 scripts/build.py --all` 构建四个 encoding 库，包含用户
    protobuf/flatbuffer/ros1/ros2 schema 自动生成；
  - `ctest` 通过；
  - 安装后独立 consumer 链接四个 encoding 库 + 适配层，成功写出四种用户消息的
    MCAP。

> 本机 Conan 默认 profile 指向 MSVC 194，但只安装了 VS2019，因此验证时显式使用
> `-s compiler.version=192` 或缓存 194 包 + v142 toolset。正常开发机应使用与
> 编译器匹配的 profile。

---

## 13. 已知限制与 TODO

1. **官方 schema 的 Studio 兼容性仍需完整验证**：当前有 schema 名、编码、
   依赖段和部分精确 payload 测试；全量消息的 Studio/MCAP 回放回归属于 M4。
2. **官方生成物依赖固定工具版本**：Protobuf 使用 3.21.12、FlatBuffers 25.9.23
   生成；升级时需要重新生成 `generated/official/` 并跑完整测试。
3. **ROS 2 `ros2idl` 未实现**：只实现 `ros2msg` + `cdr`；`ros2idl` 需要独立 schema
   文本与 target。
4. **XCDR2 未实现**：当前只实现 XCDR1；XCDR2 的 representation identifier 与
   DHEADER 规则需要按 DDS-XTypes 单独实现并测试。
5. **schema 去重键是 `(name, encoding)`**：假设同名同编码的 schema bytes 一致；如果
   生成流水线产生不一致版本，需要升级为内容哈希或显式拒绝。
6. **扁平 schema name 未做运行时校验**：适配层信任 `T::schema().name` 与 `.bfbs`
   reflection 名称一致；生产可在 CI 增加 `.bfbs` 解析校验。
7. **`conan create` 可分发包未实现**：当前 recipe 面向 `conan install`；完整 Conan
   package 需要 component 级 `package_info()` 与 CMake 导出对齐。
8. **protobuf 3.21.12 已弃用**：升级时同步更新 lockfile、descriptor set 和 ABI 验证。
9. **适配层非线程安全**：单实例多线程写入需要外部锁。
10. **MCAP profile 为空**：混合编码文件使用空 profile；纯 ROS 录制可按需改为
    `ros1`/`ros2`。
11. **安装包级别的依赖查找未按 target 拆分**：一个 `foxglove_messagesConfig.cmake`
    会统一 `find_dependency(mcap)`，并在构建时开启 flatbuffers 的情况下
    `find_dependency(flatbuffers)`。target 级别仍然是隔离的（protobuf target 不链接
    flatbuffers/ROS），但如果要求“只装 protobuf 时连 flatbuffers 的 config 都不查”，
    需要拆成独立 CMake 包/Conan 包。
12. **用户 schemas/ 自动生成有类型限制**：Protobuf 只支持顶层 message；FlatBuffers
    每个 `.fbs` 一个 `root_type`；ROS 1/2 只支持基础标量/字符串及其
    vector/固定数组，嵌套类型、`Header`、`time`、`duration` 会报错。该限制适用于
    `schemas/{protobuf,flatbuffer,ros1,ros2}` 下的用户扩展，不适用于已生成的官方
    快照；`generated/user/` 是构建脚本产物，不提交；核心 CMake/Conan 仍不运行
    protoc/flatc，只有 `scripts/build.py` 会调用用户生成器。
13. **共享库导出/ABI 仍未提供**：`FOXGLOVE_MESSAGES_PIC=ON` 已支持把静态库链入
    Linux `.so` 插件；完整 `SHARED` 构建仍需要导出宏、`MCAP_PUBLIC` 和运行时
    依赖策略，见 8.1。
14. **McapReader 是 eager 读取**：构造时加载全部 schema/channel/message 到内存，
    适合工具和测试；大文件使用 `McapStreamReader` 单遍回调处理。
15. **共享库/PIC 与 WebSocket/SDK 扩展仍在 M3/M4**：当前 SDK 只覆盖消息库、
    writer、reader、schema registry；WebSocket server 和远程网关不在本阶段。

---

## 14. 设计结论

该骨架满足以下硬约束：

- CMake 与 Conan 构建期不运行 protoc/flatc/ROS 生成器；
- schema 字节为编译期静态数组，`schema()` 零分配；
- 公开头文件不含 mcap、Protobuf、FlatBuffers、ROS 运行时头文件；
- 四条编码路径可独立启用、独立链接；
- 安装后可通过 `find_package(foxglove_messages CONFIG)` 使用；
- 编码字符串与 MCAP registry 严格一致；
- 预留用户消息扩展点：编译期类型契约、类型擦除注册/写入 API、
  `foxglove_messages_headers` include-only target，以及可选的
  `FOXGLOVE_MESSAGES_USER_DIR` 用户目录；
- 所有不确定点均以 TODO + 核验命令标注，没有编造 API。

---

## 15. 用户消息扩展

`foxglove-messages` 本身已经支持用户消息，不需要再创建独立工程。扩展指南见
[extending-messages.md](extending-messages.md)。核心设计做了四件事：

1. **编译期契约**：`McapWriter` 的模板方法只要求 `T::schema()`、
   `T::message_encoding()` 和 `encode()`，不要求用户类型继承任何基类；
2. **类型擦除 API**：`register_topic(topic, Schema, message_encoding)` 与
   `write(topic, data, len, time)` 让动态 protobuf、运行时 IDL、插件消息或已经
   编码好的字节流也能接入；
3. **CMake 扩展点**：`foxglove::foxglove_messages_headers` 提供无运行时的公共
   include 布局/C++17；`FOXGLOVE_MESSAGES_USER_DIR` 在 `install(EXPORT)` 之前
   引入用户 CMakeLists，用户目标可选择是否随包安装/导出；
4. **schemas/ 自动生成**：`scripts/build.py` 在 CMake 之前运行
   `scripts/generate_user_messages.py`，把
   `schemas/{protobuf,flatbuffer,ros1,ros2}` 下的用户定义生成到
   `generated/user/<encoding>/`，并直接并入对应的四个 encoding 库。
   核心 CMake/Conan 仍然不运行 protoc/flatc。

可复制的完整样例在
[examples/custom_message](../examples/custom_message/README.md)，通用构建脚本在
[scripts/build.py](../scripts/build.py)。样例演示了：自定义 `.proto` → 离线
descriptor 数组 → `schema()`/`encode()` → CMake 消息库 → 应用通过适配层写入。
脚本支持 `--all`、`--with-*`、`--user-dir`、`--run-examples`、`--refresh-lock`、
`--conan-setting`、`--protoc`、`--flatc`、`--skip-user-messages` 等参数。

用户消息没有独立的 per-file 库：它们被并入四个 encoding 库。应用链接对应的
encoding 库与 `foxglove::foxglove_mcap_adapter`；编码依赖方向保持单向。

---

## 16. 官方消息集路线图

### 16.1 固定快照

官方 Foxglove schema 以只读快照形式固定在
[`schemas/official/sdk-v0.31.0`](../schemas/official/sdk-v0.31.0)：

- 上游：`foxglove/foxglove-sdk`；
- tag：`sdk/v0.31.0`；
- commit：`fe4b7159c19bfc5b594a38481b517c1140def810`；
- 许可：MIT，见快照内 `LICENSE`；
- 内容：`proto/foxglove/*.proto`、`flatbuffer/*.fbs`、`ros1/*.msg`、
  `ros2/*.msg`；
- 不包含：JSON Schema、OMG IDL、TypeScript 生成物。

快照目前已接入四个 encoding 库：Protobuf/FlatBuffers/ROS 1/2 的 wrapper 由
`scripts/generate_official_messages.py` /
`scripts/generate_official_ros_messages.py` 生成到 `generated/official/`。
M2 仍需做 ROS 字节级/Studio 兼容性验证；旧的最小 PointCloud stand-in 已移除。

### 16.2 清点结论

完整的只读清点与差距见
[official-schema-inventory.md](official-schema-inventory.md)。关键数据：

- Protobuf：48 个文件、48 个顶层 message、6 个 message 内 enum、27 个 import
  （含 Timestamp/Duration）、45 个 repeated 字段；无嵌套 message、map、oneof。
- FlatBuffers：51 个文件、49 个 table、2 个 struct、6 个 enum、49 个
  root_type、27 个 include。
- ROS 1/2：各 43 个 `.msg`、222 个字段；大量 `time`/`duration`、
  `geometry_msgs`、`builtin_interfaces` 和 `foxglove_msgs` 自定义类型。
- 结论：Protobuf/FlatBuffers 可在 M1 先完成；ROS 依赖图和标准类型映射是 M2
  的主要工作量。

### 16.3 里程碑

| 阶段 | 范围 | 完成标准 |
|---|---|---|
| M1 | 官方 Protobuf/FlatBuffers 全量接入 | 48/51 个 wrapper 编入库；官方 smoke test + 安装 consumer 通过；最小 stand-in 已删除 |
| M2 | 官方 ROS 1/2 全量接入 | 43+43 个 `.msg`、标准类型、time/duration、常量、依赖图生成并编入库；编译/smoke/精确 Color/Pose 测试通过；剩余字节级全量 Studio 验证 |
| M3 | 通用 SDK API | `SchemaRegistry` + eager/streaming `McapReader` + `FOXGLOVE_MESSAGES_PIC` 已实现；完整共享库、WebSocket 待补 |
| M4 | 兼容性与发布 | 官方 manifest 全量 schema 测试、183 schema MCAP 读写测试、GitHub Actions Windows/Linux workflow 已加入；Studio/MCAP 实际回放、版本发布说明待补 |

### 16.4 设计约束

- 官方 schema 文件只读，不在生成过程中修改；
- 生成器输出与内置/用户生成物分开，避免与 `generated/user/` 混淆；
- CMake/Conan 仍不运行 protoc/flatc；生成由 `scripts/build.py` 或显式开发
  命令完成；
- 四编码仍按 encoding 分库，不因官方全量引入而合并成单一库；
- 官方 `.proto`/`.fbs` 的 C++ 命名空间原本都是 `foxglove`，同时 include 会
  冲突；生成器将 C++ 命名空间重映射为 `foxglove_pb` / `foxglove_fb`，
  schema 名仍是 `foxglove.*`，公共 wrapper 位于
  `foxglove::schemas::{protobuf,flatbuffer}`；
- 官方 ROS wrapper 位于 `foxglove::schemas::{ros1,ros2}`，标准依赖位于
  `geometry_msgs` / `builtin_interfaces` 子命名空间；schema 名仍是
  `foxglove_msgs/...`；
- 任何“官方兼容”结论必须有 schema 字节、字段编号和 MCAP 输出测试支撑。
