# Custom user-message example. This file is a template for in-tree extensions;
# it is added only when FOXGLOVE_MESSAGES_BUILD_EXAMPLES=ON.
#
# The message library:
#   * exposes only its own headers,
#   * links foxglove::foxglove_messages_headers for the core include layout,
#   * links the Protobuf runtime PRIVATE because its .cpp uses CodedOutputStream.
#
# The application links the message library and foxglove_mcap_adapter. The
# message library itself never links the adapter.

add_library(example_custom_message STATIC
  src/custom_message.cpp)

target_include_directories(example_custom_message PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_link_libraries(example_custom_message
  PUBLIC foxglove::foxglove_messages_headers
  PRIVATE protobuf::libprotobuf)

target_compile_features(example_custom_message PUBLIC cxx_std_17)

add_executable(write_custom_message main.cpp)
target_link_libraries(write_custom_message PRIVATE
  example_custom_message
  foxglove::foxglove_mcap_adapter)
target_compile_features(write_custom_message PRIVATE cxx_std_17)
