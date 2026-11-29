#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Vector3.hpp>
#include <foxglove/schemas/ros1/geometry_msgs/Quaternion.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class FrameTransform {
public:
  Time timestamp{};
  std::string parent_frame_id{};
  std::string child_frame_id{};
  geometry_msgs::Vector3 translation{};
  geometry_msgs::Quaternion rotation{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const FrameTransform& value);

}  // namespace foxglove::schemas::ros1
