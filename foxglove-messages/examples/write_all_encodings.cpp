// Writes one MCAP file containing every enabled encoding. Each encoding gets a
// distinct channel; the adapter dispatches purely on T::schema() and
// T::message_encoding(), so this file contains no encoding-specific logic.
//
// Build: cmake -DFOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON ...
// Run:   ./write_all_encodings   (writes write_all_encodings.mcap in the CWD)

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

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

namespace {

template <typename T>
void write_three(foxglove::McapWriter& writer, const std::string& topic, const T& sample) {
  writer.register_topic<T>(topic);
  for (std::uint64_t index = 0; index < 3; ++index) {
    // Same logical payload, three log times. A real producer would update the
    // message fields here.
    writer.write(topic, sample, 1'000'000'000ULL + index);
  }
}

}  // namespace

int main() {
  const std::string path = "write_all_encodings.mcap";

  try {
    foxglove::McapWriter writer(path);

    foxglove::schemas::protobuf::PointCloud protobuf_cloud;
    protobuf_cloud.message().set_frame_id("map");
    protobuf_cloud.message().set_point_stride(16);
    write_three(writer, "/point_cloud/protobuf", protobuf_cloud);

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
    foxglove::schemas::flatbuffer::PointCloud flatbuffer_cloud;
    flatbuffer_cloud.message().frame_id = "map";
    flatbuffer_cloud.message().point_stride = 16;
    write_three(writer, "/point_cloud/flatbuffer", flatbuffer_cloud);
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
    foxglove::schemas::ros1::PointCloud ros1_cloud;
    ros1_cloud.frame_id = "map";
    ros1_cloud.point_stride = 16;
    write_three(writer, "/point_cloud/ros1", ros1_cloud);
#endif

#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
    foxglove::schemas::ros2::PointCloud ros2_cloud;
    ros2_cloud.frame_id = "map";
    ros2_cloud.point_stride = 16;
    write_three(writer, "/point_cloud/ros2", ros2_cloud);
#endif

    writer.close();
    std::cout << "wrote " << path << " (3 messages per enabled encoding)\n";
  } catch (const std::exception& error) {
    std::cerr << "write_all_encodings failed: " << error.what() << "\n";
    return 1;
  }

  return 0;
}
