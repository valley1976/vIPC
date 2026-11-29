#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Time.hpp>
#include <foxglove/schemas/ros2/builtin_interfaces/Duration.hpp>
#include <foxglove/schemas/ros2/KeyValuePair.hpp>
#include <foxglove/schemas/ros2/ArrowPrimitive.hpp>
#include <foxglove/schemas/ros2/CubePrimitive.hpp>
#include <foxglove/schemas/ros2/SpherePrimitive.hpp>
#include <foxglove/schemas/ros2/CylinderPrimitive.hpp>
#include <foxglove/schemas/ros2/LinePrimitive.hpp>
#include <foxglove/schemas/ros2/TriangleListPrimitive.hpp>
#include <foxglove/schemas/ros2/TextPrimitive.hpp>
#include <foxglove/schemas/ros2/ModelPrimitive.hpp>
#include <foxglove/schemas/ros2/detail/writer.hpp>

namespace foxglove::schemas::ros2 {

class SceneEntity {
public:
  builtin_interfaces::Time timestamp{};
  std::string frame_id{};
  std::string id{};
  builtin_interfaces::Duration lifetime{};
  bool frame_locked{};
  std::vector<KeyValuePair> metadata{};
  std::vector<ArrowPrimitive> arrows{};
  std::vector<CubePrimitive> cubes{};
  std::vector<SpherePrimitive> spheres{};
  std::vector<CylinderPrimitive> cylinders{};
  std::vector<LinePrimitive> lines{};
  std::vector<TriangleListPrimitive> triangles{};
  std::vector<TextPrimitive> texts{};
  std::vector<ModelPrimitive> models{};
  static constexpr std::size_t kAlignment = 4;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros2Writer& writer, const SceneEntity& value);

}  // namespace foxglove::schemas::ros2
