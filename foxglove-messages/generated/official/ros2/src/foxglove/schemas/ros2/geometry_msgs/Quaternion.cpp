#include <foxglove/schemas/ros2/geometry_msgs/Quaternion.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

void write(detail::Ros2Writer& writer, const Quaternion& value) {
  writer.align(8);
  writer.align(8);
  writer.write_f64(value.x);
  writer.align(8);
  writer.write_f64(value.y);
  writer.align(8);
  writer.write_f64(value.z);
  writer.align(8);
  writer.write_f64(value.w);
}

}  // namespace foxglove::schemas::ros2::geometry_msgs
