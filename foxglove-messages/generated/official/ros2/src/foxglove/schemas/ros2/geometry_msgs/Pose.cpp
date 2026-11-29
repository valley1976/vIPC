#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

void write(detail::Ros2Writer& writer, const Pose& value) {
  writer.align(8);
  write(writer, value.position);
  write(writer, value.orientation);
}

}  // namespace foxglove::schemas::ros2::geometry_msgs
