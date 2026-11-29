#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

class Vector3 {
public:
  double x{};
  double y{};
  double z{};
  static constexpr std::size_t kAlignment = 8;


};

void write(detail::Ros2Writer& writer, const Vector3& value);

}  // namespace foxglove::schemas::ros2::geometry_msgs
