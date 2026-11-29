# Local shim: foxglove-messages only builds its ROS 2 encoding path here.
# Its CMakeLists still probes protobuf; satisfy the configure-time check
# without pulling in protobuf headers or libraries.
set(Protobuf_FOUND TRUE)
set(protobuf_FOUND TRUE)

if (NOT TARGET protobuf::libprotobuf)
  add_library(protobuf::libprotobuf INTERFACE IMPORTED)
endif()
