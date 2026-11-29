#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class Time {
public:
  std::uint32_t sec{};
  std::uint32_t nsec{};


};

void write(detail::Ros1Writer& writer, const Time& value);

}  // namespace foxglove::schemas::ros1
