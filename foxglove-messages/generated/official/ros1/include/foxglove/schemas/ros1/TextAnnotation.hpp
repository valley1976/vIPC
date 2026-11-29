#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/Point2.hpp>
#include <foxglove/schemas/ros1/Color.hpp>
#include <foxglove/schemas/ros1/Color.hpp>
#include <foxglove/schemas/ros1/KeyValuePair.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class TextAnnotation {
public:
  Time timestamp{};
  Point2 position{};
  std::string text{};
  double font_size{};
  Color text_color{};
  Color background_color{};
  std::vector<KeyValuePair> metadata{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const TextAnnotation& value);

}  // namespace foxglove::schemas::ros1
