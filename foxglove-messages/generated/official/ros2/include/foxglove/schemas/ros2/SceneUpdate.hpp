#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/SceneEntityDeletion.hpp>
#include <foxglove/schemas/ros2/SceneEntity.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class SceneUpdate {
public:
  std::vector<SceneEntityDeletion> deletions{};
  std::vector<SceneEntity> entities{};
  static constexpr std::size_t kAlignment = 4;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const SceneUpdate& value);

}  // namespace foxglove::schemas::ros2
