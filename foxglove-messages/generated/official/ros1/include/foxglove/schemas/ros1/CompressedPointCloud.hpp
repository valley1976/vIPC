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

class CompressedPointCloud {
public:
  Time timestamp{};
  std::string frame_id{};
  geometry_msgs::Pose pose{};
  std::vector<std::uint8_t> data{};
  std::string format{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const CompressedPointCloud& value);

}  // namespace foxglove::schemas::ros1
