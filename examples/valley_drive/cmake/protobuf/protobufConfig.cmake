# Local shim: foxglove-messages only builds the ROS 2 encoding path here.
# The protobuf target is needed at configure time by its CMakeLists, but the
# protobuf library itself is excluded from the build.
if (NOT TARGET protobuf::libprotobuf)
  add_library(protobuf::libprotobuf INTERFACE IMPORTED)
endif()
