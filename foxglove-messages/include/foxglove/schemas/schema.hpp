#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace foxglove {

// Schema registration information required by an MCAP Schema record.
//
// The original interface contract only carried encoding/data/data_len. MCAP
// also requires a schema name, and the adapter must not guess it from RTTI, so
// `name` is added here. Every generated message type returns a fully qualified
// name appropriate for its encoding:
//   protobuf   -> foxglove_messages.PointCloud
//   flatbuffer -> foxglove_messages.PointCloud (reflection Object full name)
//   ros1msg    -> foxglove_messages/PointCloud
//   ros2msg    -> foxglove_messages/msg/PointCloud
//
// `data` points at compile-time storage owned by the generated message type and
// remains valid for the lifetime of the process. schema() performs no
// allocation.
struct Schema {
  std::string_view name;
  std::string_view encoding;
  const std::uint8_t* data;
  std::size_t data_len;
};

// Canonical MCAP registry strings. Keep these in sync with
// https://mcap.dev/spec/registry and with the encoding table in docs/design.md.
namespace encoding {

inline constexpr std::string_view kSchemaProtobuf = "protobuf";
inline constexpr std::string_view kSchemaFlatbuffer = "flatbuffer";
inline constexpr std::string_view kSchemaRos1 = "ros1msg";
inline constexpr std::string_view kSchemaRos2 = "ros2msg";

inline constexpr std::string_view kMessageProtobuf = "protobuf";
inline constexpr std::string_view kMessageFlatbuffer = "flatbuffer";
inline constexpr std::string_view kMessageRos1 = "ros1";
inline constexpr std::string_view kMessageRos2Cdr = "cdr";

}  // namespace encoding
}  // namespace foxglove
