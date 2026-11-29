# 用户消息扩展指南

本指南说明如何在不修改 `foxglove-messages` 核心适配层、不重建现有
`PointCloud` 示例的前提下，加入自己的消息类型。

---

## 1. 三种扩展方式

| 方式 | 适用场景 | 入口 |
|---|---|---|
| 编译期消息类型 | 已有 protoc/flatc/ROS 生成代码，类型在编译期确定 | `McapWriter::register_topic<T>()` / `write<T>()` |
| 类型擦除 API | 动态 protobuf、运行时 IDL、插件消息、已经拿到字节流 | `register_topic(topic, Schema, message_encoding)` / `write(topic, data, len, time)` |
| CMake 用户目录 | 在库工程内构建用户消息目标，并随安装包导出 | `-DFOXGLOVE_MESSAGES_USER_DIR=<dir>` |

三种方式可以混用。消息库不需要链接 `foxglove_mcap_adapter`；最终应用程序链接
适配层即可。

`foxglove-messages` 本身已经支持用户消息，不需要再创建独立工程。下面的“用户
目录”可以是任意路径（库外目录也可以），核心只是通过 `FOXGLOVE_MESSAGES_USER_DIR`
把它加入构建。

### 1.1 最简单：把消息文件放进 schemas/<encoding>/

四个 encoding 目录各自对应一个库：

| 目录 | 生成库 |
|---|---|
| `schemas/protobuf/*.proto` | `foxglove_messages_protobuf` |
| `schemas/flatbuffer/*.fbs` | `foxglove_messages_flatbuffer` |
| `schemas/ros1/<package>/*.msg` | `foxglove_messages_ros1` |
| `schemas/ros2/<package>/*.msg` | `foxglove_messages_ros2` |

添加文件后执行：

```bash
python scripts/build.py
```

构建脚本会调用 `scripts/generate_user_messages.py`：

- Protobuf 用 protoc，FlatBuffers 用 flatc，ROS 用内置基础 `.msg` 解析器；
- 生成 `generated/user/<encoding>/{include,src,cpp}`；
- 生成物直接并入对应的四个 encoding 库，不再创建额外的 per-file 库；
- 如果存在 FlatBuffers/ROS 用户文件，脚本会自动启用对应 CMake/Conan 开关。

应用链接对应 encoding 库：

```cmake
target_link_libraries(my_app PRIVATE
  foxglove::foxglove_messages_protobuf   # 或 _flatbuffer / _ros1 / _ros2
  foxglove::foxglove_mcap_adapter)
```

头文件命名空间：

```cpp
#include <user_messages/protobuf/my_pkg/MyMessage.hpp>  // protobuf
#include <user_messages/flatbuffer/MyTable.hpp>          // flatbuffers root type
#include <user_messages/ros1/my_pkg/MyMessage.hpp>       // ros1
#include <user_messages/ros2/my_pkg/MyMessage.hpp>       // ros2
```

限制：

- Protobuf：顶层 message；嵌套 message 报错；用户 proto 只能 import 其他用户
  proto，不能 import 官方快照或外部 proto。
- FlatBuffers：每个 `.fbs` 一个 `root_type`；生成 object API。
- ROS 1/2：支持基础标量/字符串及其 vector/固定数组；嵌套类型、`Header`、
  `time`、`duration` 会明确报错。
- 用户扩展与 `schemas/official/` 的官方快照相互独立；不要修改官方快照。
- 核心 CMake/Conan 仍不运行 protoc/flatc；生成发生在 `scripts/build.py`，
  核心只编译 `generated/user` 中的结果。
- `--protoc PATH` / `--flatc PATH` 可指定工具；`--skip-user-messages` 跳过生成。

### 1.2 最快验证

```bash
python scripts/build.py --examples --run-examples
```

如果 Conan 检测到的编译器版本与本地实际安装不一致，追加
`--conan-setting compiler.version=192`（或你的版本）。脚本会构建并运行一个可直接
复制的用户消息样例；样例源码在
[examples/custom_message](../examples/custom_message/README.md)。

---

## 2. 编译期消息契约

用户消息类型只需满足以下三个静态/成员函数：

```cpp
class MyMessage {
public:
  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};
```

`Schema` 定义在 [schema.hpp](../include/foxglove/schemas/schema.hpp)：

```cpp
struct Schema {
  std::string_view name;       // MCAP schema.name
  std::string_view encoding;   // protobuf / flatbuffer / ros1msg / ros2msg
  const std::uint8_t* data;
  std::size_t data_len;
};
```

要求：

- `schema().data` 必须指向**静态生命周期**的 schema 字节，`schema()` 不做运行时分配；
- `schema().name` 与 `schema().encoding` 在调用期间有效即可，MCAP 会复制；
- `encode()` 的缓冲契约：
  - `ptr == nullptr` 或 `len < needed`：把所需长度写入 `encoded_len`，返回 `false`；
  - 缓冲区足够：写入载荷，`encoded_len = 实际长度`，返回 `true`；
- 消息类不需要继承任何基类，也不需要包含 MCAP 或运行时头文件。

---

## 3. 编码注册表对照

| 路径 | `schema.encoding` | `message_encoding` | `schema.data` | `schema.name` 示例 |
|---|---|---|---|---|
| Protobuf | `protobuf` | `protobuf` | `FileDescriptorSet` | `my.pkg.MyMessage` |
| FlatBuffers | `flatbuffer` | `flatbuffer` | `.bfbs` 二进制 schema | `my.pkg.MyMessage` |
| ROS 1 | `ros1msg` | `ros1` | 拼接 `.msg` 文本 | `my_pkg/MyMessage` |
| ROS 2 | `ros2msg` | `cdr` | ROS 2 `.msg` 文本 | `my_pkg/msg/MyMessage` |
| ROS 2 IDL（预留） | `ros2idl` | `cdr` | `.idl` 文本 | `my_pkg/msg/MyMessage` |

FlatBuffers 的 `schema.data` 必须是 `flatc -b --schema` 生成的 `.bfbs`，不能用
`.fbs` 源码文本代替。ROS 2 payload 必须是 CDR 流，并带 RTPS SerializedPayload
封装头；仅写字段字节会被下游解码器拒绝。

---

## 4. 方式 A：加入一个编译期消息类型

### 4.1 头文件

公开头文件不要包含 Protobuf/FlatBuffers/ROS/MCAP 头；只暴露普通字段和上面的三
个函数。例如：

```cpp
// include/my_pkg/my_message.pb.hpp
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>

namespace my_pkg {
class MyMessage {
public:
  std::string frame_id;
  std::uint32_t value = 0;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};
}
```

### 4.2 实现文件

一个实现文件放 schema 字节和 `schema()/message_encoding()`，另一个放 `encode()`；
也可以合并。Protobuf 示例：

```cpp
#include <my_pkg/my_message.pb.hpp>
#include <google/protobuf/io/coded_stream.h>

namespace my_pkg {
namespace {
constexpr std::uint8_t kSchema[] = { /* FileDescriptorSet bytes */ };
}

foxglove::Schema MyMessage::schema() noexcept {
  return {"my.pkg.MyMessage", "protobuf", kSchema, sizeof(kSchema)};
}
std::string_view MyMessage::message_encoding() noexcept { return "protobuf"; }

bool MyMessage::encode(std::uint8_t* ptr, std::size_t len,
                       std::size_t* encoded_len) const {
  // 根据真实字段计算 required，再按 wire format 写 tag/varint/bytes。
  // 也可调用 protoc 生成消息的 SerializeToArray()，但要先算好 ByteSizeLong()。
  // 返回值的缓冲契约见第 2 节。
}
}
```

### 4.3 schema 字节的生成

开发期离线生成，构建期绝不调用生成器：

```bash
protoc --descriptor_set_out=my_message.desc --include_imports \
       --proto_path=. my_message.proto
python tools/embed_binary.py my_message.desc --name kMyMessageSchema
```

FlatBuffers：

```bash
flatc -b --schema -o . my_message.fbs   # 生成 my_message.bfbs
python tools/embed_binary.py my_message.bfbs --name kMyMessageBfbs
```

ROS 1 / ROS 2 直接嵌入 `.msg` 文本；有依赖类型时：

- ROS 1：根定义后追加 `MSG: pkg/Type` 段；
- ROS 2：根定义后追加 `===` 段，`schema.name` 使用 `pkg/msg/Type`。

### 4.4 CMake（库外构建，推荐）

```cmake
find_package(foxglove_messages CONFIG REQUIRED)

add_library(my_messages STATIC
  src/my_message.pb.cpp
)
target_include_directories(my_messages PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

# 只给公共 include 布局和 C++17；不引入任何运行时
target_link_libraries(my_messages PUBLIC foxglove::foxglove_messages_headers)

# 如果实现文件使用 Protobuf runtime，按需链接：
target_link_libraries(my_messages PRIVATE protobuf::libprotobuf)
# FlatBuffers 实现则链接 flatbuffers::flatbuffers；ROS 1/2 不需要额外运行时。
```

应用：

```cpp
#include <foxglove/mcap_adapter.hpp>
#include <my_pkg/my_message.pb.hpp>

foxglove::McapWriter writer("out.mcap");
my_pkg::MyMessage msg;
msg.frame_id = "map";
msg.value = 42;

writer.register_topic<my_pkg::MyMessage>("/my/message");
writer.write("/my/message", msg, 1'000'000'000ULL);
writer.close();
```

链接关系：`my_messages` 只提供消息符号；应用同时链接
`foxglove::foxglove_mcap_adapter`。用户消息库不要链接适配层，避免依赖倒置。

```cmake
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE
  my_messages
  foxglove::foxglove_mcap_adapter)
```

### 4.5 CMake（库内构建）

把用户目录放到任意位置，保证其中有 `CMakeLists.txt`，然后：

```bash
cmake --preset conan-default -DFOXGLOVE_MESSAGES_USER_DIR="D:/path/to/my_messages"
# 或单配置生成器
cmake --preset conan-release -DFOXGLOVE_MESSAGES_USER_DIR="D:/path/to/my_messages"
```

父工程会在 `install(EXPORT)` 之前 `add_subdirectory` 该目录。用户
`CMakeLists.txt` 可直接使用 `foxglove::foxglove_messages_headers` 和已启用的编码
目标；如果希望用户消息随包安装/导出，使用：

```cmake
install(TARGETS my_messages
  EXPORT foxglove_messagesTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
```

参考 [examples/custom_message/CMakeLists.txt](../examples/custom_message/CMakeLists.txt)
的写法：用户消息库链接 `foxglove::foxglove_messages_headers`，按需 PRIVATE 链接
运行时；应用链接消息库与适配层。一个完整可编译的样例在
[examples/custom_message](../examples/custom_message/README.md)；构建它：

```bash
python scripts/build.py --examples
# 或
cmake --preset conan-default -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON
cmake --build --preset conan-release
```

---

## 5. 方式 B：类型擦除 / 动态消息

如果消息类型在运行时才确定，或者你已经拿到完整编码后的载荷，不需要构造
`T::schema()`/`T::encode()`，直接使用 `McapWriter` 的扩展重载：

```cpp
#include <foxglove/mcap_adapter.hpp>

foxglove::Schema schema{
  "my.pkg.DynamicMessage",  // schema.name
  "protobuf",               // schema.encoding
  schema_bytes.data(),      // FileDescriptorSet / .bfbs / .msg 文本
  schema_bytes.size(),
};

writer.register_topic("/dynamic", schema, "protobuf");

std::vector<std::uint8_t> payload = /* 已编码的 protobuf/flatbuffer/cdr 载荷 */;
writer.write("/dynamic", payload.data(), payload.size(), 1'000'000'000ULL);
writer.close();
```

生命周期：

- `schema.data/name/encoding` 只需在 `register_topic()` 调用期间有效，MCAP 会复制；
- `payload` 只需在 `write()` 调用期间有效，MCAP 同步写入；`data == nullptr` 且
  `len != 0` 会抛 `std::runtime_error`；
- 同一个 topic 再次注册时，schema 和 message encoding 必须一致，否则抛
  `std::runtime_error`。

适用场景：`google::protobuf::DynamicMessage`、运行时加载的 `.bfbs`、插件消息、
Python/其他语言绑定桥接、已经由外部序列化器生成好的载荷。

### 5.1 新增编码路径

适配层不 `switch(message_encoding)`，只把 `Schema` 与字节载荷交给 MCAP。因此如果
未来 MCAP registry 增加新的 schema/message encoding，不需要改
`mcap_adapter.cpp`：只需新增消息类型（或直接走类型擦除 API），提供符合 registry
的 `schema.encoding`、`message_encoding`、schema 字节与序列化实现。CMake 侧按需
增加一个静态库 target，并保持公开头不泄漏该编码的运行时头。

---

## 6. 依赖隔离

- 公开头文件只包含标准库和 `foxglove/schemas/schema.hpp`；
- 运行时头文件（`google/protobuf/*`、`flatbuffers/*`、ROS 头）只出现在 `.cpp`；
- 用户消息库：
  - ROS 1/2：只链接 `foxglove::foxglove_messages_headers`；
  - Protobuf 实现：额外 PRIVATE 链接 `protobuf::libprotobuf`，或复用
    `foxglove::foxglove_messages_protobuf`；
  - FlatBuffers 实现：额外 PRIVATE 链接 `flatbuffers::flatbuffers`，或复用
    `foxglove::foxglove_messages_flatbuffer`；如果安装包构建时
    `with_flatbuffers=False`，该 target 不存在，需要自行 `find_package(flatbuffers)`
    或用 `-o with_flatbuffers=True` 重新构建；
- 应用链接 `foxglove::foxglove_mcap_adapter`（或 `foxglove::foxglove_messages`）；
- 不要在用户消息库里定义 `MCAP_IMPLEMENTATION`；整个程序只由适配层拥有该 TU。

---

## 7. 测试建议

1. `encode(nullptr, 0, &size)` 返回 false，且 size 等于预期长度；
2. 缓冲区小 1 字节时返回 false，并回填所需长度；
3. 缓冲区足够时返回 true，`written == size`；
4. 对固定样例逐字节比对 Protobuf/ROS 1/ROS 2 载荷；
5. 写入 MCAP 后用 `mcap::McapReader` 断言：
   - channel 的 `messageEncoding`；
   - schema 的 `encoding` 与 `name`；
   - schema data 非空；
   - 每个 topic 的消息数；
6. 对 FlatBuffers 用 flatc 生成的代码 + `flatbuffers::Verifier` 做开发期校验
   （生成器不进入构建）。

---

## 8. 常见陷阱

1. **编码字符串写错**：必须是 `protobuf`、`flatbuffer`、`ros1msg`、`ros2msg`、
   `ros1`、`ros2`、`cdr`；大小写敏感。
2. **FlatBuffers 用 `.fbs` 文本当 schema**：必须用 `.bfbs`。
3. **ROS 2 只写字段、不写 RTPS 封装头**：CDR 载荷要以 `00 01 00 00` 开头，并按
   CDR 规则对齐。
4. **schema 字节生命周期不是静态**：`schema()` 返回的指针必须长期有效；用户动态
   注册时，MCAP 在注册调用内复制，之后可以释放。
5. **同一 topic 注册不同类型**：适配层会抛错；换 topic 或确保 schema/encoding 一致。
6. **公开头文件包含运行时头**：会破坏依赖隔离，也会把 Protobuf/FlatBuffers/ROS
   的 include 路径暴露给所有消费方。
7. **构建期调用 protoc/flatc/rosmsg**：本库明确禁止；生成放在开发期，产物提交。
8. **用户目标未导出**：库外构建不需要导出；库内构建若要随包安装，必须把目标加入
   `foxglove_messagesTargets`，并安装对应头文件。
9. **用户目标依赖未在包配置中 find_dependency**：如果用户消息链接了额外第三方库，
   需要在包配置中补充相应的 `find_dependency`，或把用户消息拆成独立包。
10. **共享 MCAP 场景**：本工程按静态库设计，PUBLIC 定义了 `MCAP_PUBLIC=`；如果改成
    共享 MCAP，需要移除该定义并重新设计导出宏。

---

## 9. 最小接入清单

- [ ] 选择编码路径，确认 `schema.encoding` / `message_encoding`；
- [ ] 生成并提交 schema 字节（`FileDescriptorSet` / `.bfbs` / `.msg` 文本）；
- [ ] 实现 `schema()`、`message_encoding()`、`encode()`；
- [ ] 公开头不包含运行时/MCAP 头；
- [ ] CMake 链接 `foxglove::foxglove_messages_headers`，按需 PRIVATE 链接运行时；
- [ ] 应用链接 `foxglove::foxglove_mcap_adapter` 并注册 topic；
- [ ] 增加 encode 契约测试和 MCAP 读回测试；
- [ ] 如果随包安装，补 install/export 与需要的 `find_dependency`；
- [ ] 用 `python scripts/build.py --all --examples` 做一次完整回归。

更完整的工程背景见 [design.md](design.md)。
