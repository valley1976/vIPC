// Writes every official schema through the type-erased MCAP path, then reads
// it back with McapReader. This is a schema-registry/MCAP compatibility test;
// encoding-specific payload correctness is covered by the official smoke tests.

#include <foxglove/mcap_adapter.hpp>
#include <foxglove/schemas/protobuf/manifest.hpp>

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
#include <foxglove/schemas/flatbuffer/manifest.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
#include <foxglove/schemas/ros1/manifest.hpp>
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
#include <foxglove/schemas/ros2/manifest.hpp>
#endif

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    std::cerr << "FAIL: " << what << "\n";
    ++failures;
  }
}

struct EncodingSchemas {
  std::string_view name;
  std::string_view message_encoding;
  const std::vector<foxglove::Schema>* schemas;
};

void write_all(foxglove::McapWriter& writer, const EncodingSchemas& encoding,
               std::size_t& total, std::uint64_t& time) {
  for (const auto& schema : *encoding.schemas) {
    const std::string topic =
      "/schema/" + std::string(encoding.name) + "/" + std::to_string(total);
    writer.register_topic(topic, schema, encoding.message_encoding);
    const std::uint8_t payload = 0;
    writer.write(topic, &payload, 1, time++);
    ++total;
  }
}

}  // namespace

int main() {
  const std::string path = "official_schemas.mcap";
  std::error_code error;
  std::filesystem::remove(path, error);

  const auto protobuf = foxglove::schemas::protobuf::manifest::all_schemas();
  std::vector<EncodingSchemas> encodings{
    {"protobuf", "protobuf", &protobuf},
  };
#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
  const auto flatbuffer = foxglove::schemas::flatbuffer::manifest::all_schemas();
  encodings.push_back({"flatbuffer", "flatbuffer", &flatbuffer});
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
  const auto ros1 = foxglove::schemas::ros1::manifest::all_schemas();
  encodings.push_back({"ros1", "ros1", &ros1});
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
  const auto ros2 = foxglove::schemas::ros2::manifest::all_schemas();
  encodings.push_back({"ros2", "cdr", &ros2});
#endif

  std::size_t total = 0;
  std::uint64_t time = 1;
  try {
    foxglove::McapWriter writer(path);
    for (const auto& encoding : encodings) {
      write_all(writer, encoding, total, time);
    }
    writer.close();
  } catch (const std::exception& write_error) {
    std::cerr << "FAIL: schema writer threw: " << write_error.what() << "\n";
    return 1;
  }

  try {
    foxglove::McapReader reader(path);
    check(reader.schemas().size() == total, "all-schema schema count");
    check(reader.channels().size() == total, "all-schema channel count");
    check(reader.messages().size() == total, "all-schema message count");
    for (const auto& encoding : encodings) {
      for (const auto& schema : *encoding.schemas) {
        const foxglove::SchemaInfo* found =
          reader.find_schema(schema.name, schema.encoding);
        check(found != nullptr,
              "missing schema " + std::string(schema.name));
      }
    }
  } catch (const std::exception& read_error) {
    std::cerr << "FAIL: schema reader threw: " << read_error.what() << "\n";
    return 1;
  }

  std::filesystem::remove(path, error);

  if (failures != 0) {
    std::cerr << failures << " official MCAP schema check(s) failed\n";
    return 1;
  }
  std::cout << "official schema MCAP test passed for " << total
            << " schema(s)\n";
  return 0;
}
