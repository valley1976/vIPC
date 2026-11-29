// Custom-message extension example.
//
// This is the user-side counterpart of generated/src/point_cloud.pb.cpp: it owns
// its schema bytes and its wire-format encoder, and does not modify any core
// library file. CMake and Conan never run protoc here.
//
// Reproduction (development machine only):
//   protoc --descriptor_set_out=examples/custom_message/proto/custom_message.desc \
//          --include_imports \
//          --proto_path=examples/custom_message/proto \
//          examples/custom_message/proto/custom_message.proto
//   python tools/embed_binary.py \
//          examples/custom_message/proto/custom_message.desc \
//          --name kCustomMessageSchema

#include <example/custom_message.hpp>

#include <google/protobuf/io/coded_stream.h>

#include <limits>
#include <string_view>

namespace example {
namespace {

// FileDescriptorSet for:
//   syntax = "proto3"; package example_msgs;
//   message CustomMessage { string text = 1; uint32 id = 2; }
static constexpr std::uint8_t kCustomMessageSchema[] = {
    0x0a, 0x61, 0x0a, 0x14, 0x63, 0x75, 0x73, 0x74, 0x6f, 0x6d, 0x5f, 0x6d,
    0x65, 0x73, 0x73, 0x61, 0x67, 0x65, 0x2e, 0x70, 0x72, 0x6f, 0x74, 0x6f,
    0x12, 0x0c, 0x65, 0x78, 0x61, 0x6d, 0x70, 0x6c, 0x65, 0x5f, 0x6d, 0x73,
    0x67, 0x73, 0x22, 0x33, 0x0a, 0x0d, 0x43, 0x75, 0x73, 0x74, 0x6f, 0x6d,
    0x4d, 0x65, 0x73, 0x73, 0x61, 0x67, 0x65, 0x12, 0x12, 0x0a, 0x04, 0x74,
    0x65, 0x78, 0x74, 0x18, 0x01, 0x20, 0x01, 0x28, 0x09, 0x52, 0x04, 0x74,
    0x65, 0x78, 0x74, 0x12, 0x0e, 0x0a, 0x02, 0x69, 0x64, 0x18, 0x02, 0x20,
    0x01, 0x28, 0x0d, 0x52, 0x02, 0x69, 0x64, 0x62, 0x06, 0x70, 0x72, 0x6f,
    0x74, 0x6f, 0x33,
};

constexpr std::string_view kSchemaName = "example_msgs.CustomMessage";

// field 1 (text) is length-delimited; field 2 (id) is a varint.
constexpr std::uint32_t kTagText = (1u << 3) | 2u;
constexpr std::uint32_t kTagId = (2u << 3) | 0u;

std::size_t encoded_size(const CustomMessage& message) {
  std::size_t size = 0;
  if (!message.text.empty()) {
    size += 1;
    size += google::protobuf::io::CodedOutputStream::VarintSize32(
      static_cast<std::uint32_t>(message.text.size()));
    size += message.text.size();
  }
  if (message.id != 0) {
    size += 1 + google::protobuf::io::CodedOutputStream::VarintSize32(message.id);
  }
  return size;
}

}  // namespace

foxglove::Schema CustomMessage::schema() noexcept {
  return foxglove::Schema{
    kSchemaName,
    foxglove::encoding::kSchemaProtobuf,
    kCustomMessageSchema,
    sizeof(kCustomMessageSchema),
  };
}

std::string_view CustomMessage::message_encoding() noexcept {
  return foxglove::encoding::kMessageProtobuf;
}

bool CustomMessage::encode(std::uint8_t* ptr, std::size_t len,
                           std::size_t* encoded_len) const {
  if (encoded_len == nullptr) {
    return false;
  }
  if (text.size() > std::numeric_limits<std::uint32_t>::max()) {
    *encoded_len = 0;
    return false;
  }

  const std::size_t needed = encoded_size(*this);
  *encoded_len = needed;
  if (ptr == nullptr || len < needed) {
    return false;
  }
  if (needed > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    *encoded_len = 0;
    return false;
  }

  std::uint8_t* cursor = ptr;
  if (!text.empty()) {
    cursor = google::protobuf::io::CodedOutputStream::WriteVarint32ToArray(kTagText, cursor);
    cursor = google::protobuf::io::CodedOutputStream::WriteVarint32ToArray(
      static_cast<std::uint32_t>(text.size()), cursor);
    cursor = google::protobuf::io::CodedOutputStream::WriteRawToArray(
      text.data(), static_cast<int>(text.size()), cursor);
  }
  if (id != 0) {
    cursor = google::protobuf::io::CodedOutputStream::WriteVarint32ToArray(kTagId, cursor);
    cursor = google::protobuf::io::CodedOutputStream::WriteVarint32ToArray(id, cursor);
  }
  return static_cast<std::size_t>(cursor - ptr) == needed;
}

}  // namespace example
