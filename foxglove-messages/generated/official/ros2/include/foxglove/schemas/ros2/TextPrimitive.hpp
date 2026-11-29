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

class TextPrimitive {
public:
  geometry_msgs::Pose pose{};
  bool billboard{};
  double font_size{};
  bool scale_invariant{};
  Color color{};
  std::string text{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const TextPrimitive& value);

}  // namespace foxglove::schemas::ros2
