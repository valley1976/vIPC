cmake_minimum_required(VERSION 3.20)

project(foxglove_messages
  VERSION 0.1.0
  DESCRIPTION "Foxglove message types and MCAP encoding adapters"
  LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# ---------------------------------------------------------------------------
# Options. The with_* switches mirror the Conan 2 options of the same name.
# conanfile.py generate() pins these cache variables from the Conan options so
# "conan install -o with_flatbuffers=True" cannot silently disagree with CMake.
# ---------------------------------------------------------------------------
option(FOXGLOVE_MESSAGES_BUILD_EXAMPLES "Build examples" OFF)
option(FOXGLOVE_MESSAGES_BUILD_TESTS "Build tests and enable CTest" OFF)
option(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS "Build the FlatBuffers encoding path" OFF)
option(FOXGLOVE_MESSAGES_WITH_ROS1 "Build the ROS 1 encoding path" OFF)
option(FOXGLOVE_MESSAGES_WITH_ROS2 "Build the ROS 2 encoding path" OFF)
option(FOXGLOVE_MESSAGES_PIC
  "Build static libraries as position-independent code for embedding in shared libraries" OFF)
set(FOXGLOVE_MESSAGES_USER_DIR "" CACHE PATH
  "Optional directory containing user message extensions (must have CMakeLists.txt)")

if(FOXGLOVE_MESSAGES_PIC)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# The Conan MSVC toolchain leaves ExceptionHandling empty for these targets.
# The adapter uses exceptions for error reporting, so make the MSVC setting
# explicit instead of relying on generator defaults.
if(MSVC)
  add_compile_options(/EHsc)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# Dependencies. Only enabled encodings contribute a find_package/target.
# protobuf and mcap are always required; flatbuffers is optional.
# ---------------------------------------------------------------------------
# Conan's CMakeDeps produces protobuf-config.cmake, so the lowercase package
# name is tried first. The fallback supports system installs that only provide
# CMake's FindProtobuf module (which sets Protobuf_FOUND and the same
# protobuf::libprotobuf target).
find_package(protobuf QUIET)
if(NOT protobuf_FOUND)
  find_package(Protobuf REQUIRED)
endif()
find_package(mcap REQUIRED)

if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS)
  find_package(flatbuffers REQUIRED)
endif()

# TODO: verify exported target names against the generated configs. Conan
# Center currently exports protobuf::libprotobuf, mcap::mcap, and
# flatbuffers::flatbuffers; other packagings may differ.
if(NOT TARGET protobuf::libprotobuf)
  message(FATAL_ERROR "protobuf::libprotobuf target not found; check protobuf-config.cmake")
endif()
if(NOT TARGET mcap::mcap)
  message(FATAL_ERROR "mcap::mcap target not found; check mcap-config.cmake")
endif()
if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS AND NOT TARGET flatbuffers::flatbuffers)
  message(FATAL_ERROR
    "flatbuffers::flatbuffers target not found; inspect the generated "
    "flatbuffers-config.cmake / flatbuffersTargets.cmake and update the target name")
endif()

# Public include layout used by every target. Official generated headers are
# added by each encoding target; src/mcap_adapter.hpp is mirrored into the build
# tree below so build and install consumers use the same include spelling.
set(FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/foxglove")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/src/mcap_adapter.hpp"
  "${CMAKE_CURRENT_BINARY_DIR}/include/foxglove/mcap_adapter.hpp"
  COPYONLY)

set(FOXGLOVE_MESSAGES_INSTALL_TARGETS
  foxglove_messages_headers
  foxglove_messages_protobuf
  foxglove_mcap_adapter
  foxglove_messages)

# Include-only target for user message libraries. Downstream code can link
# foxglove::foxglove_messages_headers to get the public include layout and C++17
# without pulling in Protobuf, FlatBuffers, ROS, or MCAP.
add_library(foxglove_messages_headers INTERFACE)
add_library(foxglove::foxglove_messages_headers ALIAS foxglove_messages_headers)
target_include_directories(foxglove_messages_headers INTERFACE
  ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS})
target_compile_features(foxglove_messages_headers INTERFACE cxx_std_17)

# ---------------------------------------------------------------------------
# Per-encoding message libraries. PUBLIC/PRIVATE boundaries are the isolation
# mechanism: protobuf consumers only see Protobuf, FlatBuffers consumers only
# see FlatBuffers, and ROS 1/2 consumers see neither runtime.
# ---------------------------------------------------------------------------
file(GLOB_RECURSE FOXGLOVE_MESSAGES_OFFICIAL_PROTOBUF_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/generated/official/protobuf/cpp/*.pb.cc"
  "${CMAKE_CURRENT_SOURCE_DIR}/generated/official/protobuf/src/*.cpp")
add_library(foxglove_messages_protobuf STATIC
  ${FOXGLOVE_MESSAGES_OFFICIAL_PROTOBUF_SOURCES})
add_library(foxglove::foxglove_messages_protobuf ALIAS foxglove_messages_protobuf)
target_include_directories(foxglove_messages_protobuf PUBLIC
  ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS}
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/generated/official/protobuf/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(foxglove_messages_protobuf PUBLIC protobuf::libprotobuf)
target_compile_features(foxglove_messages_protobuf PUBLIC cxx_std_17)

if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS)
  file(GLOB_RECURSE FOXGLOVE_MESSAGES_OFFICIAL_FLATBUFFER_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/official/flatbuffer/src/*.cpp")
  add_library(foxglove_messages_flatbuffer STATIC
    ${FOXGLOVE_MESSAGES_OFFICIAL_FLATBUFFER_SOURCES})
  add_library(foxglove::foxglove_messages_flatbuffer ALIAS foxglove_messages_flatbuffer)
  target_include_directories(foxglove_messages_flatbuffer PUBLIC
    ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS}
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/generated/official/flatbuffer/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_link_libraries(foxglove_messages_flatbuffer PUBLIC flatbuffers::flatbuffers)
  target_compile_features(foxglove_messages_flatbuffer PUBLIC cxx_std_17)
  list(APPEND FOXGLOVE_MESSAGES_INSTALL_TARGETS foxglove_messages_flatbuffer)
endif()

if(FOXGLOVE_MESSAGES_WITH_ROS1)
  file(GLOB_RECURSE FOXGLOVE_MESSAGES_OFFICIAL_ROS1_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/official/ros1/src/*.cpp")
  add_library(foxglove_messages_ros1 STATIC
    ${FOXGLOVE_MESSAGES_OFFICIAL_ROS1_SOURCES})
  add_library(foxglove::foxglove_messages_ros1 ALIAS foxglove_messages_ros1)
  target_include_directories(foxglove_messages_ros1 PUBLIC
    ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS}
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/generated/official/ros1/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_features(foxglove_messages_ros1 PUBLIC cxx_std_17)
  # Intentionally no ROS 1 runtime dependency: serialization is implemented
  # in-library.
  list(APPEND FOXGLOVE_MESSAGES_INSTALL_TARGETS foxglove_messages_ros1)
endif()

if(FOXGLOVE_MESSAGES_WITH_ROS2)
  file(GLOB_RECURSE FOXGLOVE_MESSAGES_OFFICIAL_ROS2_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/official/ros2/src/*.cpp")
  add_library(foxglove_messages_ros2 STATIC
    ${FOXGLOVE_MESSAGES_OFFICIAL_ROS2_SOURCES})
  add_library(foxglove::foxglove_messages_ros2 ALIAS foxglove_messages_ros2)
  target_include_directories(foxglove_messages_ros2 PUBLIC
    ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS}
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/generated/official/ros2/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
  target_compile_features(foxglove_messages_ros2 PUBLIC cxx_std_17)
  # Intentionally no ROS 2 runtime dependency: XCDR1 + RTPS framing is
  # implemented in-library.
  list(APPEND FOXGLOVE_MESSAGES_INSTALL_TARGETS foxglove_messages_ros2)
endif()

# ---------------------------------------------------------------------------
# User messages generated from schemas/{protobuf,flatbuffer,ros1,ros2} by
# scripts/generate_user_messages.py. Generated sources are appended to the four
# encoding libraries: foxglove_messages_protobuf / _flatbuffer / _ros1 / _ros2.
# Core CMake does not run protoc/flatc/ROS generators.
# ---------------------------------------------------------------------------
function(foxglove_messages_apply_user_sources target encoding)
  set(user_root "${CMAKE_CURRENT_SOURCE_DIR}/generated/user/${encoding}")
  file(GLOB_RECURSE user_sources CONFIGURE_DEPENDS
    "${user_root}/src/*.cpp"
    "${user_root}/cpp/*.pb.cc")
  if(user_sources)
    target_sources(${target} PRIVATE ${user_sources})
    set(user_public_includes
      $<BUILD_INTERFACE:${user_root}/include>
      $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    # protobuf/flatbuffer generated headers can include each other by their
    # original relative paths; ROS has no proto include subtree.
    if(encoding STREQUAL "protobuf" OR encoding STREQUAL "flatbuffer")
      list(APPEND user_public_includes
        $<BUILD_INTERFACE:${user_root}/include/user_messages/${encoding}/proto>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/user_messages/${encoding}/proto>)
    endif()
    target_include_directories(${target}
      PUBLIC ${user_public_includes}
      PRIVATE $<BUILD_INTERFACE:${user_root}/cpp>)
    install(DIRECTORY "${user_root}/include/"
      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  endif()
endfunction()

foxglove_messages_apply_user_sources(foxglove_messages_protobuf protobuf)
if(TARGET foxglove_messages_flatbuffer)
  foxglove_messages_apply_user_sources(foxglove_messages_flatbuffer flatbuffer)
endif()
if(TARGET foxglove_messages_ros1)
  foxglove_messages_apply_user_sources(foxglove_messages_ros1 ros1)
endif()
if(TARGET foxglove_messages_ros2)
  foxglove_messages_apply_user_sources(foxglove_messages_ros2 ros2)
endif()

# ---------------------------------------------------------------------------
# MCAP adapter. It links every enabled message library but keeps MCAP private:
# the public header has no mcap includes. The build-tree header mirror keeps
# "#include <foxglove/mcap_adapter.hpp>" identical in-tree and after install.
# ---------------------------------------------------------------------------
add_library(foxglove_mcap_adapter STATIC src/mcap_adapter.cpp)
add_library(foxglove::foxglove_mcap_adapter ALIAS foxglove_mcap_adapter)
target_include_directories(foxglove_mcap_adapter PUBLIC
  ${FOXGLOVE_MESSAGES_PUBLIC_INCLUDE_DIRS}
  $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>)

set(FOXGLOVE_MESSAGES_ADAPTER_PUBLIC_LIBS foxglove_messages_protobuf)
if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS)
  list(APPEND FOXGLOVE_MESSAGES_ADAPTER_PUBLIC_LIBS foxglove_messages_flatbuffer)
endif()
if(FOXGLOVE_MESSAGES_WITH_ROS1)
  list(APPEND FOXGLOVE_MESSAGES_ADAPTER_PUBLIC_LIBS foxglove_messages_ros1)
endif()
if(FOXGLOVE_MESSAGES_WITH_ROS2)
  list(APPEND FOXGLOVE_MESSAGES_ADAPTER_PUBLIC_LIBS foxglove_messages_ros2)
endif()

target_link_libraries(foxglove_mcap_adapter
  PUBLIC ${FOXGLOVE_MESSAGES_ADAPTER_PUBLIC_LIBS}
  PRIVATE mcap::mcap)
target_compile_features(foxglove_mcap_adapter PUBLIC cxx_std_17)

# MCAP's visibility.hpp marks MCAP_IMPLEMENTATION symbols __declspec(dllexport)
# and all other inclusions __declspec(dllimport), which is wrong for the static
# libraries built here (MSVC emits LNK4217 warnings otherwise). Emptying the
# macro PUBLIC keeps every MCAP inclusion in the same static-link model. If this
# project ever builds MCAP as a shared library, remove this definition.
target_compile_definitions(foxglove_mcap_adapter PUBLIC MCAP_PUBLIC=)

# Convenience umbrella target. Linking foxglove::foxglove_messages brings in the
# adapter and every enabled encoding library.
add_library(foxglove_messages INTERFACE)
add_library(foxglove::foxglove_messages ALIAS foxglove_messages)
target_link_libraries(foxglove_messages INTERFACE foxglove_mcap_adapter)

# ---------------------------------------------------------------------------
# Examples and tests. Encoding availability is passed as FOXGLOVE_MESSAGES_HAS_*
# compile definitions so the sources can use #if without knowing CMake options.
# ---------------------------------------------------------------------------
function(foxglove_messages_apply_encoding_definitions target)
  if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS)
    target_compile_definitions(${target} PRIVATE FOXGLOVE_MESSAGES_HAS_FLATBUFFERS=1)
  endif()
  if(FOXGLOVE_MESSAGES_WITH_ROS1)
    target_compile_definitions(${target} PRIVATE FOXGLOVE_MESSAGES_HAS_ROS1=1)
  endif()
  if(FOXGLOVE_MESSAGES_WITH_ROS2)
    target_compile_definitions(${target} PRIVATE FOXGLOVE_MESSAGES_HAS_ROS2=1)
  endif()
endfunction()

if(FOXGLOVE_MESSAGES_BUILD_EXAMPLES)
  add_executable(write_all_encodings examples/write_all_encodings.cpp)
  target_link_libraries(write_all_encodings PRIVATE foxglove_mcap_adapter)
  target_compile_features(write_all_encodings PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(write_all_encodings)

  # A copyable user-message example: add_subdirectory + a standalone message
  # library that links only foxglove_messages_headers plus its own runtime.
  add_subdirectory(examples/custom_message)
endif()

if(FOXGLOVE_MESSAGES_BUILD_TESTS)
  enable_testing()
  add_executable(roundtrip_test tests/roundtrip_test.cpp)
  # mcap::mcap supplies the reader headers; MCAP_IMPLEMENTATION must NOT be
  # defined here. The reader/writer implementation is compiled once into
  # foxglove_mcap_adapter, which this test links.
  target_link_libraries(roundtrip_test PRIVATE foxglove_mcap_adapter mcap::mcap)
  target_compile_features(roundtrip_test PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(roundtrip_test)
  add_test(NAME roundtrip_test COMMAND roundtrip_test)

  add_executable(official_messages_test tests/official_messages_test.cpp)
  target_link_libraries(official_messages_test PRIVATE foxglove_mcap_adapter)
  target_compile_features(official_messages_test PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(official_messages_test)
  add_test(NAME official_messages_test COMMAND official_messages_test)

  add_executable(sdk_api_test tests/sdk_api_test.cpp)
  target_link_libraries(sdk_api_test PRIVATE foxglove_mcap_adapter)
  target_compile_features(sdk_api_test PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(sdk_api_test)
  add_test(NAME sdk_api_test COMMAND sdk_api_test)

  add_executable(official_manifest_test tests/official_manifest_test.cpp)
  target_link_libraries(official_manifest_test PRIVATE foxglove_mcap_adapter)
  target_compile_features(official_manifest_test PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(official_manifest_test)
  add_test(NAME official_manifest_test COMMAND official_manifest_test)

  add_executable(official_schema_mcap_test tests/official_schema_mcap_test.cpp)
  target_link_libraries(official_schema_mcap_test PRIVATE foxglove_mcap_adapter)
  target_compile_features(official_schema_mcap_test PRIVATE cxx_std_17)
  foxglove_messages_apply_encoding_definitions(official_schema_mcap_test)
  add_test(NAME official_schema_mcap_test COMMAND official_schema_mcap_test)

  if(FOXGLOVE_MESSAGES_WITH_ROS1 OR FOXGLOVE_MESSAGES_WITH_ROS2)
    add_executable(official_ros_test tests/official_ros_test.cpp)
    target_link_libraries(official_ros_test PRIVATE foxglove_mcap_adapter)
    target_compile_features(official_ros_test PRIVATE cxx_std_17)
    foxglove_messages_apply_encoding_definitions(official_ros_test)
    add_test(NAME official_ros_test COMMAND official_ros_test)
  endif()
endif()

# ---------------------------------------------------------------------------
# User message extension hook. The directory is added before install(EXPORT) so
# targets that call install(TARGETS ... EXPORT foxglove_messagesTargets) are
# included in the exported package. See docs/extending-messages.md.
# ---------------------------------------------------------------------------
if(FOXGLOVE_MESSAGES_USER_DIR)
  if(NOT IS_DIRECTORY "${FOXGLOVE_MESSAGES_USER_DIR}")
    message(FATAL_ERROR
      "FOXGLOVE_MESSAGES_USER_DIR does not exist: ${FOXGLOVE_MESSAGES_USER_DIR}")
  endif()
  if(NOT EXISTS "${FOXGLOVE_MESSAGES_USER_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
      "FOXGLOVE_MESSAGES_USER_DIR must contain CMakeLists.txt: ${FOXGLOVE_MESSAGES_USER_DIR}")
  endif()
  add_subdirectory("${FOXGLOVE_MESSAGES_USER_DIR}"
                   "${CMAKE_CURRENT_BINARY_DIR}/user_messages")
endif()

# ---------------------------------------------------------------------------
# Installation and CMake package export.
# ---------------------------------------------------------------------------
install(TARGETS ${FOXGLOVE_MESSAGES_INSTALL_TARGETS}
  EXPORT foxglove_messagesTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY generated/official/protobuf/include/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS)
  install(DIRECTORY generated/official/flatbuffer/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
if(FOXGLOVE_MESSAGES_WITH_ROS1)
  install(DIRECTORY generated/official/ros1/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
if(FOXGLOVE_MESSAGES_WITH_ROS2)
  install(DIRECTORY generated/official/ros2/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
endif()
install(FILES src/mcap_adapter.hpp
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/foxglove)

set(FOXGLOVE_MESSAGES_CMAKE_INSTALL_DIR
  "${CMAKE_INSTALL_LIBDIR}/cmake/foxglove_messages")

configure_package_config_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FoxgloveMessagesConfig.cmake.in"
  "${CMAKE_CURRENT_BINARY_DIR}/foxglove_messagesConfig.cmake"
  INSTALL_DESTINATION "${FOXGLOVE_MESSAGES_CMAKE_INSTALL_DIR}")

write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/foxglove_messagesConfigVersion.cmake"
  VERSION "${PROJECT_VERSION}"
  COMPATIBILITY SameMajorVersion)

install(EXPORT foxglove_messagesTargets
  FILE foxglove_messagesTargets.cmake
  NAMESPACE foxglove::
  DESTINATION "${FOXGLOVE_MESSAGES_CMAKE_INSTALL_DIR}")

install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/foxglove_messagesConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/foxglove_messagesConfigVersion.cmake"
  DESTINATION "${FOXGLOVE_MESSAGES_CMAKE_INSTALL_DIR}")

message(STATUS
  "foxglove_messages: protobuf=ON flatbuffers=${FOXGLOVE_MESSAGES_WITH_FLATBUFFERS} "
  "ros1=${FOXGLOVE_MESSAGES_WITH_ROS1} ros2=${FOXGLOVE_MESSAGES_WITH_ROS2} "
  "examples=${FOXGLOVE_MESSAGES_BUILD_EXAMPLES} tests=${FOXGLOVE_MESSAGES_BUILD_TESTS} "
  "user_dir=${FOXGLOVE_MESSAGES_USER_DIR}")
