#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/CircleAnnotation.hpp>
#include <foxglove/schemas/ros2/PointsAnnotation.hpp>
#include <foxglove/schemas/ros2/TextAnnotation.hpp>
#include <foxglove/schemas/ros2/KeyValuePair.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class ImageAnnotations {
public:
  builtin_interfaces::Time timestamp{};
  std::vector<CircleAnnotation> circles{};
  std::vector<PointsAnnotation> points{};
  std::vector<TextAnnotation> texts{};
  std::vector<KeyValuePair> metadata{};
  static constexpr std::size_t kAlignment = 4;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const ImageAnnotations& value);

}  // namespace foxglove::schemas::ros2
