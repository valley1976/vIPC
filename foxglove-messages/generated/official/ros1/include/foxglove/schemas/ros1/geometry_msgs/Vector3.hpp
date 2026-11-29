#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

class Vector3 {
public:
  double x{};
  double y{};
  double z{};


};

void write(detail::Ros1Writer& writer, const Vector3& value);

}  // namespace foxglove::schemas::ros1::geometry_msgs
