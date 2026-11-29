#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class RawImage {
public:
  builtin_interfaces::Time timestamp{};
  std::string frame_id{};
  std::uint32_t width{};
  std::uint32_t height{};
  std::string encoding{};
  std::uint32_t step{};
  std::vector<std::uint8_t> data{};
  static constexpr std::size_t kAlignment = 4;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const RawImage& value);

}  // namespace foxglove::schemas::ros2
