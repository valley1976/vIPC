#include <foxglove/schemas/ros1/Duration.hpp>

namespace foxglove::schemas::ros1 {

void write(detail::Ros1Writer& writer, const Duration& value) {
  writer.write_i32(value.sec);
  writer.write_i32(value.nsec);
}

}  // namespace foxglove::schemas::ros1
