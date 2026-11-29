#include <foxglove/schemas/ros1/geometry_msgs/Pose.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

void write(detail::Ros1Writer& writer, const Pose& value) {
  write(writer, value.position);
  write(writer, value.orientation);
}

}  // namespace foxglove::schemas::ros1::geometry_msgs
