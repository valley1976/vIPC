#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include <foxglove/schemas/schema.hpp>
#include <foxglove/CircleAnnotation.pb.h>

namespace foxglove::schemas::protobuf {

// Thin wrapper around the protoc-generated message. Fields and nested enums are
// reached through message(); schema bytes are the pinned official descriptor.
class CircleAnnotation {
public:
  ::foxglove_pb::CircleAnnotation& message() noexcept { return message_; }
  const ::foxglove_pb::CircleAnnotation& message() const noexcept { return message_; }

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;

private:
  ::foxglove_pb::CircleAnnotation message_;
};

}  // namespace foxglove::schemas::protobuf
