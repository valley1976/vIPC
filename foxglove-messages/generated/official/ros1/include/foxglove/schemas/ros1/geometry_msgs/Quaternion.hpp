#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

class Quaternion {
public:
  double x{};
  double y{};
  double z{};
  double w{};


};

void write(detail::Ros1Writer& writer, const Quaternion& value);

}  // namespace foxglove::schemas::ros1::geometry_msgs
