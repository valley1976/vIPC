#include <foxglove/schemas/ros2/builtin_interfaces/Duration.hpp>

namespace foxglove::schemas::ros2::builtin_interfaces {

void write(detail::Ros2Writer& writer, const Duration& value) {
  writer.align(4);
  writer.align(4);
  writer.write_i32(value.sec);
  writer.align(4);
  writer.write_i32(value.nanosec);
}

}  // namespace foxglove::schemas::ros2::builtin_interfaces
