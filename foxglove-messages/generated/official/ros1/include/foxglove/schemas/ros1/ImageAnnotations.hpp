#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/CircleAnnotation.hpp>
#include <foxglove/schemas/ros1/PointsAnnotation.hpp>
#include <foxglove/schemas/ros1/TextAnnotation.hpp>
#include <foxglove/schemas/ros1/KeyValuePair.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class ImageAnnotations {
public:
  Time timestamp{};
  std::vector<CircleAnnotation> circles{};
  std::vector<PointsAnnotation> points{};
  std::vector<TextAnnotation> texts{};
  std::vector<KeyValuePair> metadata{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const ImageAnnotations& value);

}  // namespace foxglove::schemas::ros1
