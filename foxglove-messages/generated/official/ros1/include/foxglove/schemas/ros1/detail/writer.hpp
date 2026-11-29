#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace foxglove::schemas::ros1::detail {

class Ros1Writer {
public:
  void write_u8(std::uint8_t value) { data_.push_back(value); }
  void write_i8(std::int8_t value) { data_.push_back(static_cast<std::uint8_t>(value)); }
  void write_bool(bool value) { data_.push_back(value ? 1 : 0); }
  void write_u16(std::uint16_t value) { write_u8(value & 0xffu); write_u8((value >> 8) & 0xffu); }
  void write_i16(std::int16_t value) { write_u16(static_cast<std::uint16_t>(value)); }
  void write_u32(std::uint32_t value) {
    for (int i = 0; i < 4; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }
  void write_i32(std::int32_t value) { write_u32(static_cast<std::uint32_t>(value)); }
  void write_u64(std::uint64_t value) {
    for (int i = 0; i < 8; ++i) write_u8(static_cast<std::uint8_t>((value >> (8 * i)) & 0xffu));
  }
  void write_i64(std::int64_t value) { write_u64(static_cast<std::uint64_t>(value)); }
  void write_f32(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u32(bits);
  }
  void write_f64(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    write_u64(bits);
  }
  void write_string(const std::string& value) {
    write_u32(static_cast<std::uint32_t>(value.size()));
    data_.insert(data_.end(), value.begin(), value.end());
  }
  const std::vector<std::uint8_t>& data() const { return data_; }

private:
  std::vector<std::uint8_t> data_;
};

}  // namespace foxglove::schemas::ros1::detail
