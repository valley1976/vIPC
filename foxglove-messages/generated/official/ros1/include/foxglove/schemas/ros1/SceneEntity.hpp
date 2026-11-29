#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/Time.hpp>
#include <foxglove/schemas/ros1/Duration.hpp>
#include <foxglove/schemas/ros1/KeyValuePair.hpp>
#include <foxglove/schemas/ros1/ArrowPrimitive.hpp>
#include <foxglove/schemas/ros1/CubePrimitive.hpp>
#include <foxglove/schemas/ros1/SpherePrimitive.hpp>
#include <foxglove/schemas/ros1/CylinderPrimitive.hpp>
#include <foxglove/schemas/ros1/LinePrimitive.hpp>
#include <foxglove/schemas/ros1/TriangleListPrimitive.hpp>
#include <foxglove/schemas/ros1/TextPrimitive.hpp>
#include <foxglove/schemas/ros1/ModelPrimitive.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class SceneEntity {
public:
  Time timestamp{};
  std::string frame_id{};
  std::string id{};
  Duration lifetime{};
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

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const SceneEntity& value);

}  // namespace foxglove::schemas::ros1
