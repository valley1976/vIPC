#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Pose.hpp>
#include <foxglove/schemas/ros2/geometry_msgs/Vector3.hpp>
#include <foxglove/schemas/ros2/Color.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class ModelPrimitive {
public:
  geometry_msgs::Pose pose{};
  geometry_msgs::Vector3 scale{};
  Color color{};
  bool override_color{};
  std::string url{};
  std::string media_type{};
  std::vector<std::uint8_t> data{};
  static constexpr std::size_t kAlignment = 8;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const ModelPrimitive& value);

}  // namespace foxglove::schemas::ros2
