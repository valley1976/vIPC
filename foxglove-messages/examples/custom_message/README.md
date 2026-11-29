# 自定义消息扩展示例

这个目录是一个可直接复制的最小用户消息：

```
proto/custom_message.proto      schema 源
proto/custom_message.desc       离线生成的 FileDescriptorSet（已提交）
include/example/custom_message.hpp
src/custom_message.cpp          schema 字节 + encode()
main.cpp                        通过 McapWriter 写入 MCAP
CMakeLists.txt                  用户消息库 + 应用目标
```

## 构建

在项目根目录：

```bash
python scripts/build.py --examples
```

或手动：

```bash
# Windows 多配置
cmake --preset conan-default -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON
cmake --build --preset conan-release
build\examples\custom_message\Release\write_custom_message.exe

# Linux 单配置
cmake --preset conan-release -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON
cmake --build --preset conan-release
build/examples/custom_message/write_custom_message
```

更省事的方式是：

```bash
python scripts/build.py --examples --run-examples
```

如果 Conan 检测到的编译器版本与本地安装不一致，追加
`--conan-setting compiler.version=192`（或你的版本）。

程序会在当前目录生成 `custom_message.mcap`，其中 channel 的
`messageEncoding` 为 `protobuf`，schema 为 `example_msgs.CustomMessage`。

## 替换成自己的消息

1. 修改 `proto/custom_message.proto`，重新生成 descriptor：
   ```bash
   protoc --descriptor_set_out=examples/custom_message/proto/custom_message.desc \
          --include_imports \
          --proto_path=examples/custom_message/proto \
          examples/custom_message/proto/custom_message.proto
   python tools/embed_binary.py \
          examples/custom_message/proto/custom_message.desc \
          --name kCustomMessageSchema
   ```
2. 把数组替换到 `src/custom_message.cpp`；
3. 修改头文件字段、`schema.name` 与 `encode()`；
4. 保持公开头不包含 Protobuf 头；
5. 在应用的 CMake 中链接你的消息库与 `foxglove::foxglove_mcap_adapter`。

完整规则见 [docs/extending-messages.md](../../docs/extending-messages.md)。
