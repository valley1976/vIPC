#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2::builtin_interfaces {

class Time {
public:
  std::int32_t sec{};
  std::uint32_t nanosec{};
  static constexpr std::size_t kAlignment = 4;


};

void write(detail::Ros2Writer& writer, const Time& value);

}  // namespace foxglove::schemas::ros2::builtin_interfaces
