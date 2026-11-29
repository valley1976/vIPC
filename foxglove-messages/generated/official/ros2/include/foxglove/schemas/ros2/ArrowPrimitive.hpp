#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class ArrowPrimitive {
public:
  geometry_msgs::Pose pose{};
  double shaft_length{};
  double shaft_diameter{};
  double head_length{};
  double head_diameter{};
  Color color{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const ArrowPrimitive& value);

}  // namespace foxglove::schemas::ros2
