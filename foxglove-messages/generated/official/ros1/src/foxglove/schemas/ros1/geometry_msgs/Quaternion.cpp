#include <foxglove/schemas/ros1/geometry_msgs/Quaternion.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

void write(detail::Ros1Writer& writer, const Quaternion& value) {
  writer.write_f64(value.x);
  writer.write_f64(value.y);
  writer.write_f64(value.z);
  writer.write_f64(value.w);
}

}  // namespace foxglove::schemas::ros1::geometry_msgs
