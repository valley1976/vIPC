#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <foxglove/schemas/ros1/detail/writer.hpp>

namespace foxglove::schemas::ros1 {

class Duration {
public:
  std::int32_t sec{};
  std::int32_t nsec{};


};

void write(detail::Ros1Writer& writer, const Duration& value);

}  // namespace foxglove::schemas::ros1
