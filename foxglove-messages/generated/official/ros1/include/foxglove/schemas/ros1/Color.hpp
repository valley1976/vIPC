#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <foxglove/schemas/schema.hpp>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class Color {
public:
  double r{};
  double g{};
  double b{};
  double a{};

  static foxglove::Schema schema() noexcept;
  static std::string_view message_encoding() noexcept;
  bool encode(std::uint8_t* ptr, std::size_t len, std::size_t* encoded_len) const;
};

void write(detail::Ros1Writer& writer, const Color& value);

}  // namespace foxglove::schemas::ros1
