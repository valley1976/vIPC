#include <foxglove/schemas/ros1/geometry_msgs/Vector3.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

void write(detail::Ros1Writer& writer, const Vector3& value) {
  writer.write_f64(value.x);
  writer.write_f64(value.y);
  writer.write_f64(value.z);
}

}  // namespace foxglove::schemas::ros1::geometry_msgs
