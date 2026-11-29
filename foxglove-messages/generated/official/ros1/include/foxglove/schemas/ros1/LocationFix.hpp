#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <array>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Vector3.hpp>
#include <foxglove/schemas/ros1/Color.hpp>
#include <foxglove/schemas/ros1/KeyValuePair.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class LocationFix {
public:
  Time timestamp{};
  std::string frame_id{};
  double latitude{};
  double longitude{};
  double altitude{};
  std::array<double, 9> position_covariance{};
  std::uint8_t position_covariance_type{};
  double heading{};
  geometry_msgs::Vector3 velocity{};
  Color color{};
  std::vector<KeyValuePair> metadata{};
  static constexpr std::uint8_t UNKNOWN = 0;
  static constexpr std::uint8_t APPROXIMATED = 1;
  static constexpr std::uint8_t DIAGONAL_KNOWN = 2;
  static constexpr std::uint8_t KNOWN = 3;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const LocationFix& value);

}  // namespace foxglove::schemas::ros1
