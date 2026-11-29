#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <foxglove/Point2_generated.h>

namespace foxglove::schemas::flatbuffer {

// Thin wrapper around the flatc object API. Fields and enums are reached
// through message(); schema bytes are the pinned official .bfbs.
class Point2 {
public:
  ::foxglove_fb::Point2T& message() noexcept { return message_; }
  const ::foxglove_fb::Point2T& message() const noexcept { return message_; }

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  ::foxglove_fb::Point2T message_;
};

}  // namespace foxglove::schemas::flatbuffer
