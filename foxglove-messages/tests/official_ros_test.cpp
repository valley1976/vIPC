// Official ROS 1/2 conformance smoke test: schema names, encoding constants,
// dependency text, and exact primitive payloads for Color.

#include <foxglove/schemas/ros1/Color.hpp>
#include <foxglove/schemas/ros1/PointCloud.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/PointCloud.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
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

std::string schema_text(const foxglove::Schema& schema) {
  return std::string(reinterpret_cast<const char*>(schema.data), schema.data_len);
}

double read_f64(const std::uint8_t* data) {
  double value = 0.0;
  std::memcpy(&value, data, sizeof(value));
  return value;
}

template <typename T>
std::vector<std::uint8_t> encode(const T& message) {
  std::size_t required = 0;
  if (message.encode(nullptr, 0, &required)) {
    return {};
  }
  std::vector<std::uint8_t> buffer(required);
  std::size_t written = 0;
  if (!message.encode(buffer.data(), buffer.size(), &written) || written != required) {
    return {};
  }
  return buffer;
}

}  // namespace

int main() {
  check(foxglove::schemas::ros1::PointCloud::schema().name == "foxglove_msgs/PointCloud",
        "ros1 PointCloud schema name");
  check(foxglove::schemas::ros1::PointCloud::schema().encoding == "ros1msg",
        "ros1 schema encoding");
  check(foxglove::schemas::ros1::PointCloud::message_encoding() == "ros1",
        "ros1 message encoding");
  check(schema_text(foxglove::schemas::ros1::PointCloud::schema()).find("MSG: geometry_msgs/Pose") != std::string::npos,
        "ros1 dependency text");
  check(schema_text(foxglove::schemas::ros1::PointCloud::schema()).find(std::string(80, '=')) != std::string::npos,
        "ros1 dependency separator");

  check(foxglove::schemas::ros2::PointCloud::schema().name == "foxglove_msgs/msg/PointCloud",
        "ros2 PointCloud schema name");
  check(foxglove::schemas::ros2::PointCloud::schema().encoding == "ros2msg",
        "ros2 schema encoding");
  check(foxglove::schemas::ros2::PointCloud::message_encoding() == "cdr",
        "ros2 message encoding");
  check(schema_text(foxglove::schemas::ros2::PointCloud::schema()).find("MSG: geometry_msgs/Pose") != std::string::npos,
        "ros2 dependency text");
  check(schema_text(foxglove::schemas::ros2::PointCloud::schema()).find(std::string(80, '=')) != std::string::npos,
        "ros2 dependency separator");

  foxglove::schemas::ros1::Color ros1_color;
  ros1_color.r = 1.0;
  ros1_color.g = 0.5;
  ros1_color.b = 0.25;
  ros1_color.a = 1.0;
  const auto ros1_payload = encode(ros1_color);
  check(ros1_payload.size() == 32, "ros1 Color payload size");
  if (ros1_payload.size() == 32) {
    check(read_f64(ros1_payload.data() + 0) == 1.0, "ros1 Color r");
    check(read_f64(ros1_payload.data() + 8) == 0.5, "ros1 Color g");
    check(read_f64(ros1_payload.data() + 16) == 0.25, "ros1 Color b");
    check(read_f64(ros1_payload.data() + 24) == 1.0, "ros1 Color a");
  }

  foxglove::schemas::ros1::geometry_msgs::Pose ros1_pose;
  ros1_pose.position.x = 1.0;
  ros1_pose.position.y = 2.0;
  ros1_pose.position.z = 3.0;
  ros1_pose.orientation.w = 1.0;
  foxglove::schemas::ros1::detail::Ros1Writer ros1_pose_writer;
  foxglove::schemas::ros1::geometry_msgs::write(ros1_pose_writer, ros1_pose);
  const auto& ros1_pose_payload = ros1_pose_writer.data();
  check(ros1_pose_payload.size() == 56, "ros1 Pose payload size");
  if (ros1_pose_payload.size() == 56) {
    check(read_f64(ros1_pose_payload.data() + 0) == 1.0, "ros1 Pose x");
    check(read_f64(ros1_pose_payload.data() + 48) == 1.0, "ros1 Pose w");
  }

  foxglove::schemas::ros2::Color ros2_color;
  ros2_color.r = 1.0;
  ros2_color.g = 0.5;
  ros2_color.b = 0.25;
  ros2_color.a = 1.0;
  const auto ros2_payload = encode(ros2_color);
  check(ros2_payload.size() == 36, "ros2 Color payload size");
  if (ros2_payload.size() >= 36) {
    check(ros2_payload[0] == 0x00 && ros2_payload[1] == 0x01 &&
            ros2_payload[2] == 0x00 && ros2_payload[3] == 0x00,
          "ros2 CDR header");
    check(read_f64(ros2_payload.data() + 4) == 1.0, "ros2 Color r");
    check(read_f64(ros2_payload.data() + 12) == 0.5, "ros2 Color g");
    check(read_f64(ros2_payload.data() + 20) == 0.25, "ros2 Color b");
    check(read_f64(ros2_payload.data() + 28) == 1.0, "ros2 Color a");
  }

  foxglove::schemas::ros2::geometry_msgs::Pose ros2_pose;
  ros2_pose.position.x = 1.0;
  ros2_pose.position.y = 2.0;
  ros2_pose.position.z = 3.0;
  ros2_pose.orientation.w = 1.0;
  foxglove::schemas::ros2::detail::Ros2Writer ros2_pose_writer;
  foxglove::schemas::ros2::geometry_msgs::write(ros2_pose_writer, ros2_pose);
  const auto& ros2_pose_payload = ros2_pose_writer.data();
  check(ros2_pose_payload.size() == 60, "ros2 Pose payload size");
  if (ros2_pose_payload.size() == 60) {
    check(ros2_pose_payload[0] == 0x00 && ros2_pose_payload[1] == 0x01,
          "ros2 Pose CDR header");
    check(read_f64(ros2_pose_payload.data() + 4) == 1.0, "ros2 Pose x");
    check(read_f64(ros2_pose_payload.data() + 52) == 1.0, "ros2 Pose w");
  }

  if (failures != 0) {
    std::cerr << failures << " official ROS check(s) failed\n";
    return 1;
  }
  std::cout << "official ROS smoke test passed\n";
  return 0;
}
