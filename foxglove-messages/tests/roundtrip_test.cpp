// Round-trip test: write one MCAP file through the adapter, then read it back
// with mcap::McapReader and assert that the registry metadata and message
// counts match the encoding table.
//
// This test includes <mcap/reader.hpp> but deliberately does NOT define
// MCAP_IMPLEMENTATION. The single implementation lives in
// src/mcap_adapter.cpp; linking foxglove_mcap_adapter supplies the reader and
// writer symbols without duplicate definitions.

#include <foxglove/mcap_adapter.hpp>
#include <foxglove/schemas/protobuf/PointCloud.hpp>

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
#include <foxglove/schemas/flatbuffer/PointCloud.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
#include <foxglove/schemas/ros1/PointCloud.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
#include <foxglove/schemas/ros2/PointCloud.hpp>
#endif

#include <mcap/reader.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

std::uint32_t read_u32_le(const std::byte* data) {
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
  return static_cast<std::uint32_t>(bytes[0]) |
         (static_cast<std::uint32_t>(bytes[1]) << 8) |
         (static_cast<std::uint32_t>(bytes[2]) << 16) |
         (static_cast<std::uint32_t>(bytes[3]) << 24);
}

struct ExpectedChannel {
  const char* topic;
  const char* schema_name;
  const char* schema_encoding;
  const char* message_encoding;
};

template <typename T>
void write_three(foxglove::McapWriter& writer, const std::string& topic, const T& sample) {
  writer.register_topic<T>(topic);
  for (std::uint64_t index = 0; index < 3; ++index) {
    writer.write(topic, sample, 1'000'000'000ULL + index);
  }
}

// Exercises the two-pass encode contract without pinning every byte; exact
// payload checks for the official messages live in the official tests.
template <typename T>
void check_encode_contract(const T& message, const std::string& label) {
  std::size_t required = 0;
  check(!message.encode(nullptr, 0, &required), label + ": size query returns false");
  check(required > 0, label + ": required size");

  std::vector<std::uint8_t> buffer(required);
  std::size_t written = 0;
  check(message.encode(buffer.data(), buffer.size(), &written), label + ": encode succeeds");
  check(written == required, label + ": written size");

  std::size_t small_written = 0;
  check(!message.encode(buffer.data(), buffer.size() - 1, &small_written),
        label + ": undersized buffer rejected");
  check(small_written == required, label + ": undersized buffer required size");
}

// Used only to prove that re-registering an existing topic with a different
// schema is rejected instead of silently writing mismatched metadata.
struct OtherMessage {
  static foxglove::Schema schema() noexcept {
    static constexpr std::uint8_t data[] = {0x00};
    return {"test.OtherMessage", "protobuf", data, sizeof(data)};
  }
  static std::string_view message_encoding() noexcept { return "protobuf"; }
  bool encode(std::uint8_t*, std::size_t, std::size_t*) const { return false; }
};

}  // namespace

int main() {
  const std::filesystem::path path = "roundtrip_test.mcap";
  std::error_code remove_error;
  std::filesystem::remove(path, remove_error);

  std::vector<ExpectedChannel> expected;
  expected.push_back(
    {"/point_cloud/protobuf", "foxglove.PointCloud", "protobuf", "protobuf"});

  try {
    foxglove::McapWriter writer(path.string());

    foxglove::schemas::protobuf::PointCloud protobuf_cloud;
    protobuf_cloud.message().set_frame_id("map");
    protobuf_cloud.message().set_point_stride(16);
    check_encode_contract(protobuf_cloud, "protobuf encode");
    write_three(writer, "/point_cloud/protobuf", protobuf_cloud);

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
    expected.push_back(
      {"/point_cloud/flatbuffer", "foxglove.PointCloud", "flatbuffer", "flatbuffer"});
    foxglove::schemas::flatbuffer::PointCloud flatbuffer_cloud;
    flatbuffer_cloud.message().frame_id = "map";
    flatbuffer_cloud.message().point_stride = 16;
    check_encode_contract(flatbuffer_cloud, "flatbuffer encode");
    write_three(writer, "/point_cloud/flatbuffer", flatbuffer_cloud);
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
    expected.push_back(
      {"/point_cloud/ros1", "foxglove_msgs/PointCloud", "ros1msg", "ros1"});
    foxglove::schemas::ros1::PointCloud ros1_cloud;
    ros1_cloud.frame_id = "map";
    ros1_cloud.point_stride = 16;
    check_encode_contract(ros1_cloud, "ros1 encode");
    write_three(writer, "/point_cloud/ros1", ros1_cloud);
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
    expected.push_back(
      {"/point_cloud/ros2", "foxglove_msgs/msg/PointCloud", "ros2msg", "cdr"});
    foxglove::schemas::ros2::PointCloud ros2_cloud;
    ros2_cloud.frame_id = "map";
    ros2_cloud.point_stride = 16;
    check_encode_contract(ros2_cloud, "ros2 encode");
    write_three(writer, "/point_cloud/ros2", ros2_cloud);
#endif

    // Type-erased user-message extension path: no C++ message class, just
    // schema bytes and an already-encoded payload. This is what dynamic
    // protobuf/IDL/plugin messages use.
    static constexpr std::uint8_t kUserSchema[] = {0x08, 0x01};
    const foxglove::Schema user_schema{
      "user.RawMessage", "protobuf", kUserSchema, sizeof(kUserSchema)};
    writer.register_topic("/user/raw", user_schema, "protobuf");
    static constexpr std::uint8_t kUserPayload[] = {0x08, 0x2a, 0x10, 0x01};
    for (std::uint64_t index = 0; index < 3; ++index) {
      writer.write("/user/raw", kUserPayload, sizeof(kUserPayload),
                   2'000'000'000ULL + index);
    }
    expected.push_back({"/user/raw", "user.RawMessage", "protobuf", "protobuf"});

    bool null_payload_threw = false;
    try {
      writer.write("/user/raw", static_cast<const std::uint8_t*>(nullptr), 1, 0);
    } catch (const std::runtime_error&) {
      null_payload_threw = true;
    }
    check(null_payload_threw, "null payload with non-zero length must throw");

    // Re-registering the protobuf topic with a different schema must fail.
    bool duplicate_schema_threw = false;
    try {
      writer.register_topic<OtherMessage>("/point_cloud/protobuf");
    } catch (const std::runtime_error&) {
      duplicate_schema_threw = true;
    }
    check(duplicate_schema_threw, "different schema on existing topic must throw");

    writer.close();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: write phase threw: " << error.what() << "\n";
    return 1;
  }

  mcap::McapReader reader;
  const mcap::Status open_status = reader.open(path.string());
  check(open_status.ok(), "open MCAP file: " + open_status.message);
  if (!open_status.ok()) {
    return 1;
  }

  const mcap::Status summary_status =
    reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan);
  check(summary_status.ok(), "read summary: " + summary_status.message);

  const auto channels = reader.channels();
  check(channels.size() == expected.size(),
        "channel count: expected " + std::to_string(expected.size()) + ", got " +
          std::to_string(channels.size()));

  for (const ExpectedChannel& item : expected) {
    const mcap::ChannelPtr channel = [&]() -> mcap::ChannelPtr {
      for (const auto& entry : channels) {
        if (entry.second->topic == item.topic) {
          return entry.second;
        }
      }
      return nullptr;
    }();

    check(channel != nullptr, std::string("missing channel ") + item.topic);
    if (!channel) {
      continue;
    }

    check(channel->messageEncoding == item.message_encoding,
          std::string("messageEncoding for ") + item.topic + ": expected " +
            item.message_encoding + ", got " + channel->messageEncoding);

    const mcap::SchemaPtr schema = reader.schema(channel->schemaId);
    check(schema != nullptr, std::string("missing schema for ") + item.topic);
    if (schema) {
      check(std::string_view(schema->encoding) == item.schema_encoding,
            std::string("schema encoding for ") + item.topic + ": expected " +
              item.schema_encoding + ", got " + schema->encoding);
      check(schema->name == item.schema_name,
            std::string("schema name for ") + item.topic + ": expected " + item.schema_name +
              ", got " + schema->name);
      check(!schema->data.empty(), std::string("empty schema data for ") + item.topic);
    }

    if (const auto& stats = reader.statistics(); stats.has_value()) {
      const auto count_it = stats->channelMessageCounts.find(channel->id);
      check(count_it != stats->channelMessageCounts.end(),
            std::string("no statistics entry for ") + item.topic);
      if (count_it != stats->channelMessageCounts.end()) {
        check(count_it->second == 3,
              std::string("message count for ") + item.topic + ": expected 3, got " +
                std::to_string(count_it->second));
      }
    } else {
      check(false, "statistics missing after summary read");
    }
  }

  std::size_t message_count = 0;
  for (const auto& view : reader.readMessages()) {
    ++message_count;
    check(view.channel != nullptr, "message without channel");
    check(view.schema != nullptr, "message without schema");
    check(view.message.dataSize > 0, "empty message payload");
    if (view.channel == nullptr || view.message.data == nullptr) {
      continue;
    }

    const std::string& topic = view.channel->topic;
    const std::byte* const data = view.message.data;
    check(view.message.dataSize >= 4, "payload too short for encoding header");
    if (view.message.dataSize < 4) {
      continue;
    }

    if (topic == "/point_cloud/protobuf") {
      // Official PointCloud starts with timestamp (field 1) only if it is set;
      // this sample sets frame_id (field 2, wire type 2).
      check(static_cast<std::uint8_t>(data[0]) == 0x12, "protobuf payload tag");
    } else if (topic == "/point_cloud/flatbuffer") {
      const std::uint32_t root_offset = read_u32_le(data);
      check(root_offset >= 4 && root_offset < view.message.dataSize,
            "flatbuffer root offset in range");
    } else if (topic == "/point_cloud/ros1") {
      // ROS1 PointCloud: 8-byte time, then frame_id length prefix.
      check(view.message.dataSize >= 12 && read_u32_le(data + 8) == 3,
            "ros1 frame_id length prefix");
    } else if (topic == "/point_cloud/ros2") {
      const auto* bytes = reinterpret_cast<const std::uint8_t*>(data);
      check(view.message.dataSize > 4 && bytes[0] == 0x00 && bytes[1] == 0x01 &&
              bytes[2] == 0x00 && bytes[3] == 0x00,
            "ros2 RTPS SerializedPayload encapsulation header");
    }
  }

  check(message_count == expected.size() * 3,
        "message count: expected " + std::to_string(expected.size() * 3) + ", got " +
          std::to_string(message_count));

  reader.close();

  if (failures == 0) {
    std::filesystem::remove(path, remove_error);
    std::cout << "roundtrip_test passed for " << expected.size() << " encoding(s)\n";
    return 0;
  }

  std::cerr << failures << " check(s) failed; " << path.string() << " kept for inspection\n";
  return 1;
}
