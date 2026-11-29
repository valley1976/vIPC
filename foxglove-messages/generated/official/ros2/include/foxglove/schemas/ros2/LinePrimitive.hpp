#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Point.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class LinePrimitive {
public:
  std::uint8_t type{};
  geometry_msgs::Pose pose{};
  double thickness{};
  bool scale_invariant{};
  std::vector<geometry_msgs::Point> points{};
  Color color{};
  std::vector<Color> colors{};
  std::vector<std::uint32_t> indices{};
  static constexpr std::uint8_t LINE_STRIP = 0;
  static constexpr std::uint8_t LINE_LOOP = 1;
  static constexpr std::uint8_t LINE_LIST = 2;
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const LinePrimitive& value);

}  // namespace foxglove::schemas::ros2
