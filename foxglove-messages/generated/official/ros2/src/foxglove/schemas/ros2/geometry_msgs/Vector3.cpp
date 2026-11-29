#include <foxglove/schemas/ros2/geometry_msgs/Vector3.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

void write(detail::Ros2Writer& writer, const Vector3& value) {
  writer.align(8);
  writer.align(8);
  writer.write_f64(value.x);
  writer.align(8);
  writer.write_f64(value.y);
  writer.align(8);
  writer.write_f64(value.z);
}

}  // namespace foxglove::schemas::ros2::geometry_msgs
