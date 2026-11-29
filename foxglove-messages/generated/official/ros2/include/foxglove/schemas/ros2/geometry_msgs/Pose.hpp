#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros2/geometry_msgs/Point.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Quaternion.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

class Pose {
public:
  geometry_msgs::Point position{};
  geometry_msgs::Quaternion orientation{};
  static constexpr std::size_t kAlignment = 8;


};

void write(detail::Ros2Writer& writer, const Pose& value);

}  // namespace foxglove::schemas::ros2::geometry_msgs
