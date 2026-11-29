#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <foxglove/TriangleListPrimitive_generated.h>

namespace foxglove::schemas::flatbuffer {

// Thin wrapper around the flatc object API. Fields and enums are reached
// through message(); schema bytes are the pinned official .bfbs.
class TriangleListPrimitive {
public:
  ::foxglove_fb::TriangleListPrimitiveT& message() noexcept { return message_; }
  const ::foxglove_fb::TriangleListPrimitiveT& message() const noexcept { return message_; }

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  ::foxglove_fb::TriangleListPrimitiveT message_;
};

}  // namespace foxglove::schemas::flatbuffer
