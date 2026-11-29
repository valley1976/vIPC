// SDK API test: SchemaRegistry + McapReader type-erased metadata/readback.

#include <foxglove/mcap_adapter.hpp>
#include <foxglove/schemas/protobuf/PointCloud.hpp>
#include <foxglove/schemas/schema_registry.hpp>

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
#include <foxglove/schemas/flatbuffer/PointCloud.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
#include <foxglove/schemas/ros1/PointCloud.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
#include <foxglove/schemas/ros2/PointCloud.hpp>
#endif

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

}  // namespace

int main() {
  const std::string path = "sdk_api_test.mcap";
  std::error_code error;
  std::filesystem::remove(path, error);

  static constexpr std::uint8_t kSchemaBytes[] = {0x01, 0x02, 0x03};
  const foxglove::Schema schema{"test.Message", "protobuf", kSchemaBytes,
                                sizeof(kSchemaBytes)};

  foxglove::SchemaRegistry registry;
  const foxglove::Schema& added = registry.add(schema);
  check(added.name == "test.Message", "registry added name");
  check(added.encoding == "protobuf", "registry added encoding");
  check(added.data_len == sizeof(kSchemaBytes), "registry added bytes");
  check(registry.size() == 1, "registry size");
  check(registry.find("test.Message", "protobuf") != nullptr, "registry find");
  check(registry.find("test.Message", "ros1") == nullptr, "registry missing");
  const auto all = registry.all();
  check(all.size() == 1 && all[0].name == "test.Message", "registry all");

  registry.add(schema);
  check(registry.size() == 1, "registry duplicate identical is idempotent");

  bool mismatch_threw = false;
  static constexpr std::uint8_t kOtherBytes[] = {0x04};
  try {
    registry.add({"test.Message", "protobuf", kOtherBytes, sizeof(kOtherBytes)});
  } catch (const std::runtime_error&) {
    mismatch_threw = true;
  }
  check(mismatch_threw, "registry duplicate different bytes throws");

  try {
    foxglove::McapWriter writer(path);
    foxglove::schemas::protobuf::PointCloud cloud;
    cloud.message().set_frame_id("map");
    cloud.message().set_point_stride(16);
    writer.register_topic<foxglove::schemas::protobuf::PointCloud>("/cloud");
    writer.write("/cloud", cloud, 100);
    writer.write("/cloud", cloud, 200);

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
    foxglove::schemas::flatbuffer::PointCloud flat_cloud;
    flat_cloud.message().frame_id = "map";
    flat_cloud.message().point_stride = 16;
    writer.register_topic<foxglove::schemas::flatbuffer::PointCloud>("/flat");
    writer.write("/flat", flat_cloud, 300);
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
    foxglove::schemas::ros1::PointCloud ros1_cloud;
    ros1_cloud.frame_id = "map";
    ros1_cloud.point_stride = 16;
    writer.register_topic<foxglove::schemas::ros1::PointCloud>("/ros1");
    writer.write("/ros1", ros1_cloud, 400);
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
    foxglove::schemas::ros2::PointCloud ros2_cloud;
    ros2_cloud.frame_id = "map";
    ros2_cloud.point_stride = 16;
    writer.register_topic<foxglove::schemas::ros2::PointCloud>("/ros2");
    writer.write("/ros2", ros2_cloud, 500);
#endif
    writer.close();
  } catch (const std::exception& error_write) {
    std::cerr << "FAIL: writer threw: " << error_write.what() << "\n";
    return 1;
  }

  std::size_t expected_schemas = 1;
  std::size_t expected_messages = 2;
#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
  ++expected_schemas;
  ++expected_messages;
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
  ++expected_schemas;
  ++expected_messages;
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
  ++expected_schemas;
  ++expected_messages;
#endif

  try {
    foxglove::McapReader reader(path);
    check(reader.schemas().size() == expected_schemas, "reader schema count");
    check(reader.channels().size() == expected_schemas, "reader channel count");
    check(reader.messages().size() == expected_messages, "reader message count");
    check(reader.find_schema("foxglove.PointCloud", "protobuf") != nullptr,
          "reader find schema");
    check(reader.find_channel("/cloud") != nullptr, "reader find channel");
    const foxglove::ChannelInfo* channel = reader.find_channel("/cloud");
    check(channel != nullptr && channel->message_encoding == "protobuf",
          "reader channel encoding");
    check(!reader.messages().empty() && !reader.messages()[0].data.empty(),
          "reader message payload");
  } catch (const std::exception& error_read) {
    std::cerr << "FAIL: reader threw: " << error_read.what() << "\n";
    return 1;
  }

  try {
    foxglove::McapStreamReader reader(path);
    check(reader.schemas().size() == expected_schemas, "stream reader schema count");
    check(reader.channels().size() == expected_schemas, "stream reader channel count");
    std::size_t count = 0;
    reader.for_each_message([&](const foxglove::MessageInfo& message) {
      ++count;
      check(!message.data.empty(), "stream reader message payload");
      return count < 1;  // stop after the first message
    });
    check(count == 1, "stream reader early stop");

    bool second_pass_threw = false;
    try {
      reader.for_each_message([](const foxglove::MessageInfo&) { return true; });
    } catch (const std::runtime_error&) {
      second_pass_threw = true;
    }
    check(second_pass_threw, "stream reader is single-pass");
  } catch (const std::exception& error_stream) {
    std::cerr << "FAIL: stream reader threw: " << error_stream.what() << "\n";
    return 1;
  }

  std::filesystem::remove(path, error);

  if (failures != 0) {
    std::cerr << failures << " SDK API check(s) failed\n";
    return 1;
  }
  std::cout << "SDK API test passed\n";
  return 0;
}
