#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>

namespace foxglove::schemas::ros2::builtin_interfaces {

void write(detail::Ros2Writer& writer, const Time& value) {
  writer.align(4);
  writer.align(4);
  writer.write_i32(value.sec);
  writer.align(4);
  writer.write_u32(value.nanosec);
}

}  // namespace foxglove::schemas::ros2::builtin_interfaces
