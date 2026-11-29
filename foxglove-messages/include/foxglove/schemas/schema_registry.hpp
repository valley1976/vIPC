#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <foxglove/schemas/schema.hpp>

namespace foxglove {

// Small in-memory registry for schema metadata. It owns copies of name,
// encoding, and schema bytes, so callers can register dynamically generated
// schemas without keeping their source buffers alive.
//
// Schemas are keyed by (name, encoding). Re-adding the identical key with
// different bytes throws std::runtime_error instead of silently replacing a
// schema that may already be referenced by a channel.
class SchemaRegistry {
public:
  const Schema& add(const Schema& schema) {
    if (schema.name.empty() || schema.encoding.empty()) {
      throw std::runtime_error("foxglove::SchemaRegistry: empty name or encoding");
    }
    if (schema.data == nullptr && schema.data_len != 0) {
      throw std::runtime_error("foxglove::SchemaRegistry: null schema data");
    }
    for (const auto& entry : entries_) {
      if (entry->schema.name == schema.name &&
          entry->schema.encoding == schema.encoding) {
        if (entry->schema.data_len != schema.data_len ||
            (schema.data_len != 0 &&
             !std::equal(entry->data.begin(), entry->data.end(), schema.data))) {
          throw std::runtime_error(
            "foxglove::SchemaRegistry: schema already registered with different bytes");
        }
        return entry->schema;
      }
    }
    auto entry = std::make_unique<Entry>(schema);
    entries_.push_back(std::move(entry));
    return entries_.back()->schema;
  }

  const Schema* find(std::string_view name, std::string_view encoding) const noexcept {
    for (const auto& entry : entries_) {
      if (entry->schema.name == name && entry->schema.encoding == encoding) {
        return &entry->schema;
      }
    }
    return nullptr;
  }

  // Returns Schema views into registry-owned storage; valid while this registry
  // (or the specific entries) remains alive.
  std::vector<Schema> all() const {
    std::vector<Schema> result;
    result.reserve(entries_.size());
    for (const auto& entry : entries_) {
      result.push_back(entry->schema);
    }
    return result;
  }

  std::size_t size() const noexcept { return entries_.size(); }
  bool empty() const noexcept { return entries_.empty(); }

private:
  struct Entry {
    explicit Entry(const Schema& source)
      : name(source.name),
        encoding(source.encoding),
        data(source.data_len == 0
               ? std::vector<std::uint8_t>{}
               : std::vector<std::uint8_t>(source.data, source.data + source.data_len)) {
      schema = Schema{name, encoding, data.empty() ? nullptr : data.data(), data.size()};
    }

    std::string name;
    std::string encoding;
    std::vector<std::uint8_t> data;
    Schema schema{};
  };

  std::vector<std::unique_ptr<Entry>> entries_;
};

}  // namespace foxglove
