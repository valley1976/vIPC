// Verifies that every generated official wrapper participates in the schema
// manifest with the expected encoding and a unique (name, encoding) key.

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

#include <iostream>
#include <set>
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

void check_manifest(const std::vector<foxglove::Schema>& schemas,
                    const std::string& label, std::string_view encoding,
                    std::size_t expected_count) {
  check(schemas.size() == expected_count,
        label + " count: expected " + std::to_string(expected_count) + ", got " +
          std::to_string(schemas.size()));
  std::set<std::string> keys;
  for (const auto& schema : schemas) {
    check(!schema.name.empty(), label + " empty name");
    check(schema.encoding == encoding, label + " encoding");
    check(schema.data != nullptr && schema.data_len != 0, label + " schema data");
    std::string key(schema.name);
    key.push_back('\0');
    key.append(schema.encoding);
    check(keys.insert(key).second, label + " duplicate schema " + std::string(schema.name));
  }
}

}  // namespace

int main() {
  check_manifest(foxglove::schemas::protobuf::manifest::all_schemas(),
                 "protobuf", "protobuf", 48);

#if defined(FOXGLOVE_MESSAGES_HAS_FLATBUFFERS)
  check_manifest(foxglove::schemas::flatbuffer::manifest::all_schemas(),
                 "flatbuffer", "flatbuffer", 49);
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS1)
  check_manifest(foxglove::schemas::ros1::manifest::all_schemas(),
                 "ros1", "ros1msg", 43);
#endif
#if defined(FOXGLOVE_MESSAGES_HAS_ROS2)
  check_manifest(foxglove::schemas::ros2::manifest::all_schemas(),
                 "ros2", "ros2msg", 43);
#endif

  if (failures != 0) {
    std::cerr << failures << " official manifest check(s) failed\n";
    return 1;
  }
  std::cout << "official manifest test passed\n";
  return 0;
}
