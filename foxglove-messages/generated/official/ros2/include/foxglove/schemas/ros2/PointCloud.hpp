#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/PackedElementField.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class PointCloud {
public:
  builtin_interfaces::Time timestamp{};
  std::string frame_id{};
  geometry_msgs::Pose pose{};
  std::uint32_t point_stride{};
  std::vector<PackedElementField> fields{};
  std::vector<std::uint8_t> data{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const PointCloud& value);

}  // namespace foxglove::schemas::ros2
