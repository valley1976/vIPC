#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <foxglove/schemas/schema.hpp>

namespace foxglove {

// Thin, encoding-agnostic façade over mcap::McapWriter.
//
// Design notes:
//   * The MCAP implementation is hidden behind a pimpl. This header does not
//     include any mcap header, so consumers do not inherit MCAP's include path
//     or its compression-library dependencies.
//   * register_topic<T>() reads T::schema() and T::message_encoding() and
//     registers the schema/channel; write<T>() calls T::encode() and forwards
//     the bytes. The adapter never switches on the encoding itself.
//   * Topics are registered once. Re-registering the same topic with the same
//     schema and message encoding is a no-op; a mismatch throws.
//   * Instances are not thread-safe; external synchronization is required if
//     one instance is shared across threads.
//
// Exception policy: construction, registration, and writes throw
// std::runtime_error on failure (bad path, unregistered topic, schema/topic
// mismatch, null payload, encode failure, MCAP write failure). close() is
// idempotent.
class McapWriter {
public:
  explicit McapWriter(const std::string& path);
  ~McapWriter();

  McapWriter(const McapWriter&) = delete;
  McapWriter& operator=(const McapWriter&) = delete;
  McapWriter(McapWriter&&) noexcept;
  McapWriter& operator=(McapWriter&&) noexcept;

  template <typename T>
  void register_topic(const std::string& topic) {
    const Schema schema = T::schema();
    register_topic(topic, schema, T::message_encoding());
  }

  // Type-erased extension API for user messages whose schema/payload are not
  // expressed as a compile-time T::schema()/T::encode() pair (dynamic protobuf
  // descriptors, runtime-generated ROS IDL, plugin messages, ...).
  //
  // `schema.name`, `schema.encoding` and `schema.data` only need to be valid for
  // the duration of this call; McapWriter copies them into the MCAP file.
  // `message_encoding` follows the MCAP registry: protobuf / flatbuffer / ros1
  // / cdr. The same topic may be registered again only with the same schema and
  // message encoding.
  void register_topic(const std::string& topic, const Schema& schema,
                      std::string_view message_encoding);

  template <typename T>
  void write(const std::string& topic, const T& msg, std::uint64_t log_time) {
    // Two-pass encode: ask for the exact size, then serialize into the
    // adapter-owned scratch buffer. This avoids a heap allocation per message
    // and keeps the public template independent of the encoding.
    std::size_t required = 0;
    (void)msg.encode(nullptr, 0, &required);
    std::vector<std::uint8_t>& buffer = scratch_buffer();
    buffer.resize(required == 0 ? 1 : required);

    std::size_t written = 0;
    if (!msg.encode(buffer.data(), buffer.size(), &written)) {
      throw std::runtime_error("foxglove::McapWriter: encode() failed for topic " + topic);
    }
    write(topic, buffer.data(), written, log_time);
  }

  // Type-erased write for the extension API above. `data` is consumed
  // synchronously; it does not need to live beyond this call.
  void write(const std::string& topic, const std::uint8_t* data, std::size_t len,
             std::uint64_t log_time);

  // Writes the MCAP footer and closes the file. Safe to call more than once.
  void close();

private:
  struct Impl;

  void register_topic_impl(const std::string& topic, const Schema& schema,
                           std::string_view message_encoding);
  void write_impl(const std::string& topic, const std::uint8_t* data, std::size_t len,
                  std::uint64_t log_time);
  std::vector<std::uint8_t>& scratch_buffer();

  std::unique_ptr<Impl> impl_;
};

// Type-erased, read-only view of one MCAP file. The reader copies schema,
// channel, and message bytes into owned vectors; callers can inspect the
// registry and payloads without linking or including mcap headers.
struct SchemaInfo {
  std::uint16_t id = 0;
  std::string name;
  std::string encoding;
  std::vector<std::uint8_t> data;
};

struct ChannelInfo {
  std::uint16_t id = 0;
  std::string topic;
  std::string message_encoding;
  std::uint16_t schema_id = 0;
};

struct MessageInfo {
  std::uint16_t channel_id = 0;
  std::uint64_t log_time = 0;
  std::uint64_t publish_time = 0;
  std::uint32_t sequence = 0;
  std::vector<std::uint8_t> data;
};

// Reads an MCAP file eagerly. Construction throws std::runtime_error on open,
// summary, or message-read failure. The encoding-specific payload is not
// decoded; use the schema/channel metadata and the raw message bytes.
class McapReader {
public:
  explicit McapReader(const std::string& path);
  ~McapReader();

  McapReader(const McapReader&) = delete;
  McapReader& operator=(const McapReader&) = delete;
  McapReader(McapReader&&) noexcept;
  McapReader& operator=(McapReader&&) noexcept;

  const std::vector<SchemaInfo>& schemas() const noexcept;
  const std::vector<ChannelInfo>& channels() const noexcept;
  const std::vector<MessageInfo>& messages() const noexcept;

  const SchemaInfo* find_schema(std::string_view name,
                                std::string_view encoding) const noexcept;
  const ChannelInfo* find_channel(std::string_view topic) const noexcept;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Streaming companion to McapReader. The constructor loads only schema/channel
// metadata; messages are copied one at a time into the callback. The callback
// returns false to stop early. A reader instance is single-pass: calling
// for_each_message() twice throws.
class McapStreamReader {
public:
  explicit McapStreamReader(const std::string& path);
  ~McapStreamReader();

  McapStreamReader(const McapStreamReader&) = delete;
  McapStreamReader& operator=(const McapStreamReader&) = delete;
  McapStreamReader(McapStreamReader&&) noexcept;
  McapStreamReader& operator=(McapStreamReader&&) noexcept;

  const std::vector<SchemaInfo>& schemas() const noexcept;
  const std::vector<ChannelInfo>& channels() const noexcept;

  const SchemaInfo* find_schema(std::string_view name,
                                std::string_view encoding) const noexcept;
  const ChannelInfo* find_channel(std::string_view topic) const noexcept;

  void for_each_message(const std::function<bool(const MessageInfo&)>& callback);

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace foxglove
