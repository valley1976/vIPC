#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2::geometry_msgs {

class Quaternion {
public:
  double x{};
  double y{};
  double z{};
  double w{};
  static constexpr std::size_t kAlignment = 8;


};

void write(detail::Ros2Writer& writer, const Quaternion& value);

}  // namespace foxglove::schemas::ros2::geometry_msgs
