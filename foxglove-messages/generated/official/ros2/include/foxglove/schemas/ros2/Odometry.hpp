#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <array>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Vector3.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Vector3.hpp>
#include <foxglove/schemas/ros2/KeyValuePair.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class Odometry {
public:
  builtin_interfaces::Time timestamp{};
  std::string frame_id{};
  std::string body_frame_id{};
  geometry_msgs::Pose pose{};
  geometry_msgs::Vector3 linear_velocity{};
  geometry_msgs::Vector3 angular_velocity{};
  std::array<double, 36> pose_covariance{};
  std::array<double, 36> velocity_covariance{};
  std::vector<KeyValuePair> metadata{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const Odometry& value);

}  // namespace foxglove::schemas::ros2
