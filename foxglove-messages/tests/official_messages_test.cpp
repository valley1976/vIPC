// Official-schema smoke test: verifies that the pinned official wrappers are
// linkable, expose the canonical foxglove.* schema names, and honor the
// two-pass encode contract. Full byte-level conformance is covered by the
// separate schema snapshot/compatibility work.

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

#include <cstddef>
#include <cstdint>
#include <iostream>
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

template <typename T>
void check_encode(const T& message, const std::string& label) {
  std::size_t required = 0;
  check(!message.encode(nullptr, 0, &required), label + ": size query returns false");
  check(required > 0, label + ": required size");

  std::vector<std::uint8_t> buffer(required);
  std::size_t written = 0;
  check(message.encode(buffer.data(), buffer.size(), &written), label + ": encode succeeds");
  check(written == required, label + ": written size");
}

}  // namespace

int main() {
  check(foxglove::schemas::protobuf::PointCloud::schema().name == "foxglove.PointCloud",
        "protobuf schema name");
  check(foxglove::schemas::protobuf::PointCloud::message_encoding() == "protobuf",
        "protobuf message encoding");

  foxglove::schemas::protobuf::PointCloud protobuf_cloud;
  protobuf_cloud.message().set_frame_id("map");
  protobuf_cloud.message().set_point_stride(16);
  check_encode(protobuf_cloud, "official protobuf encode");

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
  check(foxglove::schemas::flatbuffer::PointCloud::schema().name == "foxglove.PointCloud",
        "flatbuffer schema name");
  check(foxglove::schemas::flatbuffer::PointCloud::message_encoding() == "flatbuffer",
        "flatbuffer message encoding");

  foxglove::schemas::flatbuffer::PointCloud flatbuffer_cloud;
  flatbuffer_cloud.message().frame_id = "map";
  flatbuffer_cloud.message().point_stride = 16;
  check_encode(flatbuffer_cloud, "official flatbuffer encode");
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
  check(foxglove::schemas::ros1::PointCloud::schema().name == "foxglove_msgs/PointCloud",
        "ros1 schema name");
  check(foxglove::schemas::ros1::PointCloud::message_encoding() == "ros1",
        "ros1 message encoding");

  foxglove::schemas::ros1::PointCloud ros1_cloud;
  ros1_cloud.timestamp.sec = 1;
  ros1_cloud.frame_id = "map";
  ros1_cloud.point_stride = 16;
  check_encode(ros1_cloud, "official ros1 encode");
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
  check(foxglove::schemas::ros2::PointCloud::schema().name == "foxglove_msgs/msg/PointCloud",
        "ros2 schema name");
  check(foxglove::schemas::ros2::PointCloud::message_encoding() == "cdr",
        "ros2 message encoding");

  foxglove::schemas::ros2::PointCloud ros2_cloud;
  ros2_cloud.timestamp.sec = 1;
  ros2_cloud.frame_id = "map";
  ros2_cloud.point_stride = 16;
  check_encode(ros2_cloud, "official ros2 encode");
#endif

  if (failures != 0) {
    std::cerr << failures << " official message check(s) failed\n";
    return 1;
  }
  std::cout << "official message smoke test passed\n";
  return 0;
}
