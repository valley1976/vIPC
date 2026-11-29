#include "mcap_adapter.hpp"

// MCAP is a header-only library with an optional single-TU implementation.
// Exactly one translation unit in the final program must define
// MCAP_IMPLEMENTATION. This adapter owns that TU so that:
//   1. every consumer (examples, tests, downstream applications) can include
//      <mcap/...> headers without redefining the macro, and
//   2. the writer/reader symbols live in one object file, avoiding duplicate
//      symbol errors when several libraries include MCAP.
//
// If another TU needs MCAP definitions, link foxglove_mcap_adapter instead of
// defining MCAP_IMPLEMENTATION again. See docs/design.md ("MCAP implementation
// ownership").
#define MCAP_IMPLEMENTATION
#include <mcap/mcap.hpp>

#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace foxglove {
namespace {

std::string make_schema_key(const Schema& schema) {
  // A schema is uniquely identified in this adapter by (name, encoding). The
  // data bytes are assumed to be identical for a given key; a mismatching
  // generated artifact is a build/version error, not a runtime variation.
  std::string key;
  key.reserve(schema.name.size() + schema.encoding.size() + 1);
  key.append(schema.name);
  key.push_back('\0');
  key.append(schema.encoding);
  return key;
}

}  // namespace

struct McapWriter::Impl {
  struct ChannelState {
    mcap::ChannelId id = 0;
    std::string schema_key;
    std::string message_encoding;
    std::uint32_t sequence = 0;
  };

  mcap::McapWriter writer;
  std::unordered_map<std::string, mcap::SchemaId> schema_ids;
  std::unordered_map<std::string, ChannelState> channels;
  std::vector<std::uint8_t> scratch;
  bool closed = false;
};

McapWriter::McapWriter(const std::string& path) : impl_(std::make_unique<Impl>()) {
  // MCAP profiles are optional; an empty profile is correct for a file that
  // mixes encodings. A ROS-only writer would use "ros1" or "ros2" instead.
  mcap::McapWriterOptions options("");
  const mcap::Status status = impl_->writer.open(path, options);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapWriter: cannot open " + path + ": " + status.message);
  }
}

McapWriter::McapWriter(McapWriter&&) noexcept = default;

McapWriter& McapWriter::operator=(McapWriter&& other) noexcept {
  if (this != &other) {
    try {
      close();
    } catch (...) {
      // Match the destructor policy: move assignment is noexcept, so an
      // existing writer's close failure cannot be reported here.
    }
    impl_ = std::move(other.impl_);
  }
  return *this;
}

McapWriter::~McapWriter() {
  try {
    close();
  } catch (...) {
    // Destructors must not throw. Call close() explicitly to observe errors.
  }
}

void McapWriter::register_topic(const std::string& topic, const Schema& schema,
                                std::string_view message_encoding) {
  register_topic_impl(topic, schema, message_encoding);
}

void McapWriter::write(const std::string& topic, const std::uint8_t* data, std::size_t len,
                       std::uint64_t log_time) {
  write_impl(topic, data, len, log_time);
}

void McapWriter::register_topic_impl(const std::string& topic, const Schema& schema,
                                     std::string_view message_encoding) {
  if (!impl_) {
    throw std::runtime_error("foxglove::McapWriter: use after move");
  }
  if (impl_->closed) {
    throw std::runtime_error("foxglove::McapWriter: register_topic after close");
  }
  if (topic.empty()) {
    throw std::runtime_error("foxglove::McapWriter: empty topic");
  }
  if (schema.name.empty() || schema.encoding.empty()) {
    throw std::runtime_error("foxglove::McapWriter: schema name/encoding is empty");
  }
  if (message_encoding.empty()) {
    throw std::runtime_error("foxglove::McapWriter: message_encoding is empty");
  }
  if (schema.data == nullptr && schema.data_len != 0) {
    throw std::runtime_error("foxglove::McapWriter: schema data is null");
  }

  // Channels are registered once per topic. Re-registering the same type is a
  // no-op; re-registering a topic with a different schema is a programming
  // error and must not produce a channel whose metadata disagrees with its
  // payloads.
  const std::string schema_key = make_schema_key(schema);
  const auto channel_it = impl_->channels.find(topic);
  if (channel_it != impl_->channels.end()) {
    if (channel_it->second.schema_key != schema_key ||
        std::string_view(channel_it->second.message_encoding) != message_encoding) {
      throw std::runtime_error("foxglove::McapWriter: topic " + topic +
                               " is already registered with a different schema or encoding");
    }
    return;
  }

  mcap::SchemaId schema_id = 0;
  const auto schema_it = impl_->schema_ids.find(schema_key);
  if (schema_it == impl_->schema_ids.end()) {
    const char* const data =
      schema.data != nullptr ? reinterpret_cast<const char*>(schema.data) : "";
    mcap::Schema mcap_schema(schema.name, schema.encoding,
                             std::string_view(data, schema.data_len));
    impl_->writer.addSchema(mcap_schema);
    schema_id = mcap_schema.id;
    impl_->schema_ids.emplace(schema_key, schema_id);
  } else {
    schema_id = schema_it->second;
  }

  mcap::Channel channel(topic, message_encoding, schema_id);
  impl_->writer.addChannel(channel);
  impl_->channels.emplace(
    topic, Impl::ChannelState{channel.id, schema_key, std::string(message_encoding), 0});
}

void McapWriter::write_impl(const std::string& topic, const std::uint8_t* data,
                            std::size_t len, std::uint64_t log_time) {
  if (!impl_) {
    throw std::runtime_error("foxglove::McapWriter: use after move");
  }
  if (impl_->closed) {
    throw std::runtime_error("foxglove::McapWriter: write after close");
  }
  if (data == nullptr && len != 0) {
    throw std::runtime_error("foxglove::McapWriter: null payload with non-zero length");
  }

  const auto channel_it = impl_->channels.find(topic);
  if (channel_it == impl_->channels.end()) {
    throw std::runtime_error("foxglove::McapWriter: unregistered topic " + topic);
  }

  Impl::ChannelState& channel_state = channel_it->second;
  mcap::Message message;
  message.channelId = channel_state.id;
  message.logTime = log_time;
  message.publishTime = log_time;
  message.sequence = channel_state.sequence++;
  message.data = reinterpret_cast<const std::byte*>(data);
  message.dataSize = len;

  const mcap::Status status = impl_->writer.write(message);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapWriter: write failed for topic " + topic + ": " +
                             status.message);
  }
}

void McapWriter::close() {
  if (!impl_ || impl_->closed) {
    return;
  }
  impl_->writer.close();
  impl_->closed = true;
}

std::vector<std::uint8_t>& McapWriter::scratch_buffer() {
  if (!impl_) {
    throw std::runtime_error("foxglove::McapWriter: use after move");
  }
  return impl_->scratch;
}

struct McapReader::Impl {
  std::vector<SchemaInfo> schemas;
  std::vector<ChannelInfo> channels;
  std::vector<MessageInfo> messages;
};

McapReader::McapReader(const std::string& path) : impl_(std::make_unique<Impl>()) {
  mcap::McapReader reader;
  mcap::Status status = reader.open(path);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapReader: cannot open " + path + ": " +
                             status.message);
  }

  status = reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapReader: cannot read summary: " + status.message);
  }

  std::unordered_map<mcap::SchemaId, bool> seen_schemas;
  for (const auto& [id, channel] : reader.channels()) {
    (void)id;
    if (!channel) {
      continue;
    }
    if (channel->schemaId != 0) {
      if (seen_schemas.find(channel->schemaId) == seen_schemas.end()) {
        const mcap::SchemaPtr schema = reader.schema(channel->schemaId);
        if (!schema) {
          throw std::runtime_error("foxglove::McapReader: channel references missing schema");
        }
        SchemaInfo info;
        info.id = static_cast<std::uint16_t>(schema->id);
        info.name = schema->name;
        info.encoding = schema->encoding;
        if (schema->data.size() != 0) {
          info.data.assign(
            reinterpret_cast<const std::uint8_t*>(schema->data.data()),
            reinterpret_cast<const std::uint8_t*>(schema->data.data()) + schema->data.size());
        }
        impl_->schemas.push_back(std::move(info));
        seen_schemas.emplace(channel->schemaId, true);
      }
    }

    ChannelInfo info;
    info.id = static_cast<std::uint16_t>(channel->id);
    info.topic = channel->topic;
    info.message_encoding = channel->messageEncoding;
    info.schema_id = static_cast<std::uint16_t>(channel->schemaId);
    impl_->channels.push_back(std::move(info));
  }

  for (const auto& view : reader.readMessages()) {
    if (!view.channel) {
      throw std::runtime_error("foxglove::McapReader: message without channel");
    }
    MessageInfo info;
    info.channel_id = static_cast<std::uint16_t>(view.channel->id);
    info.log_time = view.message.logTime;
    info.publish_time = view.message.publishTime;
    info.sequence = view.message.sequence;
    if (view.message.dataSize != 0) {
      info.data.assign(
        reinterpret_cast<const std::uint8_t*>(view.message.data),
        reinterpret_cast<const std::uint8_t*>(view.message.data) + view.message.dataSize);
    }
    impl_->messages.push_back(std::move(info));
  }

  reader.close();
}

McapReader::~McapReader() = default;
McapReader::McapReader(McapReader&&) noexcept = default;

McapReader& McapReader::operator=(McapReader&& other) noexcept {
  if (this != &other) {
    impl_ = std::move(other.impl_);
  }
  return *this;
}

const std::vector<SchemaInfo>& McapReader::schemas() const noexcept {
  static const std::vector<SchemaInfo> empty;
  return impl_ ? impl_->schemas : empty;
}

const std::vector<ChannelInfo>& McapReader::channels() const noexcept {
  static const std::vector<ChannelInfo> empty;
  return impl_ ? impl_->channels : empty;
}

const std::vector<MessageInfo>& McapReader::messages() const noexcept {
  static const std::vector<MessageInfo> empty;
  return impl_ ? impl_->messages : empty;
}

const SchemaInfo* McapReader::find_schema(std::string_view name,
                                         std::string_view encoding) const noexcept {
  if (!impl_) {
    return nullptr;
  }
  for (const auto& schema : impl_->schemas) {
    if (schema.name == name && schema.encoding == encoding) {
      return &schema;
    }
  }
  return nullptr;
}

const ChannelInfo* McapReader::find_channel(std::string_view topic) const noexcept {
  if (!impl_) {
    return nullptr;
  }
  for (const auto& channel : impl_->channels) {
    if (channel.topic == topic) {
      return &channel;
    }
  }
  return nullptr;
}

struct McapStreamReader::Impl {
  mcap::McapReader reader;
  std::vector<SchemaInfo> schemas;
  std::vector<ChannelInfo> channels;
  bool consumed = false;
};

McapStreamReader::McapStreamReader(const std::string& path)
  : impl_(std::make_unique<Impl>()) {
  mcap::Status status = impl_->reader.open(path);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapStreamReader: cannot open " + path + ": " +
                             status.message);
  }
  status = impl_->reader.readSummary(mcap::ReadSummaryMethod::AllowFallbackScan);
  if (!status.ok()) {
    throw std::runtime_error("foxglove::McapStreamReader: cannot read summary: " +
                             status.message);
  }

  std::unordered_map<mcap::SchemaId, bool> seen_schemas;
  for (const auto& [id, channel] : impl_->reader.channels()) {
    (void)id;
    if (!channel) {
      continue;
    }
    if (channel->schemaId != 0 &&
        seen_schemas.find(channel->schemaId) == seen_schemas.end()) {
      const mcap::SchemaPtr schema = impl_->reader.schema(channel->schemaId);
      if (!schema) {
        throw std::runtime_error(
          "foxglove::McapStreamReader: channel references missing schema");
      }
      SchemaInfo info;
      info.id = static_cast<std::uint16_t>(schema->id);
      info.name = schema->name;
      info.encoding = schema->encoding;
      if (schema->data.size() != 0) {
        info.data.assign(
          reinterpret_cast<const std::uint8_t*>(schema->data.data()),
          reinterpret_cast<const std::uint8_t*>(schema->data.data()) + schema->data.size());
      }
      impl_->schemas.push_back(std::move(info));
      seen_schemas.emplace(channel->schemaId, true);
    }

    ChannelInfo info;
    info.id = static_cast<std::uint16_t>(channel->id);
    info.topic = channel->topic;
    info.message_encoding = channel->messageEncoding;
    info.schema_id = static_cast<std::uint16_t>(channel->schemaId);
    impl_->channels.push_back(std::move(info));
  }
}

McapStreamReader::~McapStreamReader() {
  if (impl_) {
    impl_->reader.close();
  }
}

McapStreamReader::McapStreamReader(McapStreamReader&&) noexcept = default;

McapStreamReader& McapStreamReader::operator=(McapStreamReader&& other) noexcept {
  if (this != &other) {
    if (impl_) {
      impl_->reader.close();
    }
    impl_ = std::move(other.impl_);
  }
  return *this;
}

const std::vector<SchemaInfo>& McapStreamReader::schemas() const noexcept {
  static const std::vector<SchemaInfo> empty;
  return impl_ ? impl_->schemas : empty;
}

const std::vector<ChannelInfo>& McapStreamReader::channels() const noexcept {
  static const std::vector<ChannelInfo> empty;
  return impl_ ? impl_->channels : empty;
}

const SchemaInfo* McapStreamReader::find_schema(std::string_view name,
                                               std::string_view encoding) const noexcept {
  if (!impl_) {
    return nullptr;
  }
  for (const auto& schema : impl_->schemas) {
    if (schema.name == name && schema.encoding == encoding) {
      return &schema;
    }
  }
  return nullptr;
}

const ChannelInfo* McapStreamReader::find_channel(std::string_view topic) const noexcept {
  if (!impl_) {
    return nullptr;
  }
  for (const auto& channel : impl_->channels) {
    if (channel.topic == topic) {
      return &channel;
    }
  }
  return nullptr;
}

void McapStreamReader::for_each_message(
  const std::function<bool(const MessageInfo&)>& callback) {
  if (!impl_) {
    throw std::runtime_error("foxglove::McapStreamReader: use after move");
  }
  if (!callback) {
    throw std::runtime_error("foxglove::McapStreamReader: empty callback");
  }
  if (impl_->consumed) {
    throw std::runtime_error("foxglove::McapStreamReader: messages already consumed");
  }
  impl_->consumed = true;

  for (const auto& view : impl_->reader.readMessages()) {
    if (!view.channel) {
      throw std::runtime_error("foxglove::McapStreamReader: message without channel");
    }
    MessageInfo info;
    info.channel_id = static_cast<std::uint16_t>(view.channel->id);
    info.log_time = view.message.logTime;
    info.publish_time = view.message.publishTime;
    info.sequence = view.message.sequence;
    if (view.message.dataSize != 0) {
      info.data.assign(
        reinterpret_cast<const std::uint8_t*>(view.message.data),
        reinterpret_cast<const std::uint8_t*>(view.message.data) + view.message.dataSize);
    }
    if (!callback(info)) {
      return;
    }
  }
}

}  // namespace foxglove
