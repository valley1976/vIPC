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
#include <foxglove/schemas/ros2/KeyValuePair.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class TextAnnotation {
public:
  builtin_interfaces::Time timestamp{};
  Point2 position{};
  std::string text{};
  double font_size{};
  Color text_color{};
  Color background_color{};
  std::vector<KeyValuePair> metadata{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const TextAnnotation& value);

}  // namespace foxglove::schemas::ros2
