#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/Point2.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/KeyValuePair.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class PointsAnnotation {
public:
  builtin_interfaces::Time timestamp{};
  std::uint8_t type{};
  std::vector<Point2> points{};
  Color outline_color{};
  std::vector<Color> outline_colors{};
  Color fill_color{};
  double thickness{};
  std::vector<KeyValuePair> metadata{};
  static constexpr std::uint8_t UNKNOWN = 0;
  static constexpr std::uint8_t POINTS = 1;
  static constexpr std::uint8_t LINE_LOOP = 2;
  static constexpr std::uint8_t LINE_STRIP = 3;
  static constexpr std::uint8_t LINE_LIST = 4;
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const PointsAnnotation& value);

}  // namespace foxglove::schemas::ros2
