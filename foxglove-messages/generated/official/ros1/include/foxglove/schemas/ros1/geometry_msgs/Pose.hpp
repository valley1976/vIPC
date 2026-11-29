#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/geometry_msgs/Point.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Quaternion.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

class Pose {
public:
  geometry_msgs::Point position{};
  geometry_msgs::Quaternion orientation{};


};

void write(detail::Ros1Writer& writer, const Pose& value);

}  // namespace foxglove::schemas::ros1::geometry_msgs
