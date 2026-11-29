// Writes a user-defined message through the generic McapWriter API.
// Nothing in the core library knows about example::CustomMessage.

#include <example/custom_message.hpp>
#include <foxglove/mcap_adapter.hpp>

#include <cstdint>
#include <exception>
#include <iostream>

int main() {
  const char* const path = "custom_message.mcap";

  try {
    foxglove::McapWriter writer(path);
    writer.register_topic<example::CustomMessage>("/example/custom_message");

    example::CustomMessage message;
    message.text = "hello from a user message";
    message.id = 7;
    for (std::uint64_t index = 0; index < 3; ++index) {
      writer.write("/example/custom_message", message, 2'000'000'000ULL + index);
    }

    writer.close();
    std::cout << "wrote " << path << " (3 custom messages)\n";
  } catch (const std::exception& error) {
    std::cerr << "write_custom_message failed: " << error.what() << "\n";
    return 1;
  }
  return 0;
}
