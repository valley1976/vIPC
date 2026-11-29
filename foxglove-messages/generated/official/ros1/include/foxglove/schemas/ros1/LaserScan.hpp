#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class LaserScan {
public:
  Time timestamp{};
  std::string frame_id{};
  geometry_msgs::Pose pose{};
  double start_angle{};
  double end_angle{};
  std::vector<double> ranges{};
  std::vector<double> intensities{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const LaserScan& value);

}  // namespace foxglove::schemas::ros1
