#include <foxglove/schemas/ros1/Time.hpp>

namespace foxglove::schemas::ros1 {

void write(detail::Ros1Writer& writer, const Time& value) {
  writer.write_u32(value.sec);
  writer.write_u32(value.nsec);
}

}  // namespace foxglove::schemas::ros1
