#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class SceneEntityDeletion {
public:
  Time timestamp{};
  std::uint8_t type{};
  std::string id{};
  static constexpr std::uint8_t MATCHING_ID = 0;
  static constexpr std::uint8_t ALL = 1;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const SceneEntityDeletion& value);

}  // namespace foxglove::schemas::ros1
