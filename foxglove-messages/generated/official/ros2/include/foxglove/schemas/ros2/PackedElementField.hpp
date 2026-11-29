#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class PackedElementField {
public:
  std::string name{};
  std::uint32_t offset{};
  std::uint8_t type{};
  static constexpr std::uint8_t UNKNOWN = 0;
  static constexpr std::uint8_t UINT8 = 1;
  static constexpr std::uint8_t INT8 = 2;
  static constexpr std::uint8_t UINT16 = 3;
  static constexpr std::uint8_t INT16 = 4;
  static constexpr std::uint8_t UINT32 = 5;
  static constexpr std::uint8_t INT32 = 6;
  static constexpr std::uint8_t FLOAT32 = 7;
  static constexpr std::uint8_t FLOAT64 = 8;
  static constexpr std::size_t kAlignment = 4;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const PackedElementField& value);

}  // namespace foxglove::schemas::ros2
