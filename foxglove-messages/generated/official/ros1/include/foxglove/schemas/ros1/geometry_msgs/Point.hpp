#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1::geometry_msgs {

class Point {
public:
  double x{};
  double y{};
  double z{};


};

void write(detail::Ros1Writer& writer, const Point& value);

}  // namespace foxglove::schemas::ros1::geometry_msgs
