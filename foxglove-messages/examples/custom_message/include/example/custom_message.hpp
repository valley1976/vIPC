#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include <foxglove/schemas/schema.hpp>

namespace example {

// A minimal user-defined message. Copy this pair (header + .cpp) as the starting
// point for your own message type. The public header deliberately does not
// include any Protobuf header: the runtime is used only in the .cpp.
class CustomMessage {
public:
  std::string text;
  std::uint32_t id = 0;

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

}  // namespace example
