# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

cmake_minimum_required(VERSION 3.20)
project(valley_drive LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

option(VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES
  "Use the foxglove-messages project for Foxglove message encoding" ON)
option(VALLEY_DRIVE_USE_FASTCDR
  "Use eProsima Fast CDR for camera/LiDAR CDR encoding" OFF)
if (VALLEY_DRIVE_USE_FASTCDR AND NOT VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES)
  message(FATAL_ERROR
    "VALLEY_DRIVE_USE_FASTCDR requires VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=ON")
endif()
if (VALLEY_DRIVE_USE_FASTCDR)
  find_package(fastcdr 2 CONFIG REQUIRED)
endif()
set(FOXGLOVE_MESSAGES_DIR
  "${CMAKE_CURRENT_SOURCE_DIR}/../../foxglove-messages"
  CACHE PATH "Path to the foxglove-messages project")
get_filename_component(FOXGLOVE_MESSAGES_DIR
  "${FOXGLOVE_MESSAGES_DIR}" ABSOLUTE)
set(asio_DIR "${CMAKE_CURRENT_LIST_DIR}/cmake/asio" CACHE PATH
  "Local asio shim for serve's find_dependency")
# foxglove-messages 只启用 ROS 2 编码路径；protobuf / mcap shim 只满足
# 它的 configure 检查，adapter 和 protobuf 库不会构建。
list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")
list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

if (VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES)
  if (NOT EXISTS "${FOXGLOVE_MESSAGES_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
      "foxglove-messages not found at ${FOXGLOVE_MESSAGES_DIR}; "
      "set FOXGLOVE_MESSAGES_DIR or -DVALLEY_DRIVE_USE_FOXGLOVE_MESSAGES=OFF")
  endif()
  set(FOXGLOVE_MESSAGES_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(FOXGLOVE_MESSAGES_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(FOXGLOVE_MESSAGES_WITH_FLATBUFFERS OFF CACHE BOOL "" FORCE)
  set(FOXGLOVE_MESSAGES_WITH_ROS1 OFF CACHE BOOL "" FORCE)
  set(FOXGLOVE_MESSAGES_WITH_ROS2 ON CACHE BOOL "" FORCE)
  add_subdirectory("${FOXGLOVE_MESSAGES_DIR}"
                   "${CMAKE_CURRENT_BINARY_DIR}/foxglove_messages"
                   EXCLUDE_FROM_ALL)
endif()

find_package(data REQUIRED)

if (NOT TARGET asio::asio)
  find_package(asio CONFIG QUIET)
endif()
if (NOT TARGET asio::asio)
  find_path(VALLEY_ASIO_INCLUDE asio.hpp)
  if (NOT VALLEY_ASIO_INCLUDE)
    message(FATAL_ERROR
      "asio not found: pass -DVALLEY_ASIO_INCLUDE=<asio include dir>")
  endif()
  add_library(asio::asio INTERFACE IMPORTED)
  target_include_directories(asio::asio INTERFACE ${VALLEY_ASIO_INCLUDE})
endif()

find_package(exec REQUIRED)
find_package(serve CONFIG REQUIRED)
find_package(ipc REQUIRED)

set(VALLEY_FOXGLOVE_SCHEMA_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/common/message/foxglove/jsonschema")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/RawImage.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/LaserScan.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/RadarScan.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Imu.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/LocationFix.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Odometry.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/JointState.json"
  "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Log.json")
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/RawImage.json"
     VALLEY_FOXGLOVE_RAW_IMAGE)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/LaserScan.json"
     VALLEY_FOXGLOVE_LASER_SCAN)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/RadarScan.json"
     VALLEY_FOXGLOVE_RADAR_SCAN)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Imu.json"
     VALLEY_FOXGLOVE_IMU)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/LocationFix.json"
     VALLEY_FOXGLOVE_LOCATION_FIX)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Odometry.json"
     VALLEY_FOXGLOVE_ODOMETRY)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/JointState.json"
     VALLEY_FOXGLOVE_JOINT_STATE)
file(READ "${VALLEY_FOXGLOVE_SCHEMA_DIR}/Log.json"
     VALLEY_FOXGLOVE_LOG)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/scenario.json")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/common/foxglove_schemas.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/foxglove_schemas.h"
  @ONLY)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/scenario.json" VALLEY_SCENARIO_JSON)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/scenario_builtin.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/scenario_builtin.h"
  @ONLY)

add_executable(valley_drive
  main.cpp
  common/scenario.cpp
  common/ego_model.cpp)

target_include_directories(valley_drive PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/common
  ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(valley_drive PRIVATE
  valley::data
  valley::exec
  valley::ipc
  valley::serve
  nlohmann_json::nlohmann_json
  Threads::Threads)

if (VALLEY_DRIVE_USE_FOXGLOVE_MESSAGES)
  target_link_libraries(valley_drive PRIVATE foxglove::foxglove_messages_ros2)
  target_compile_definitions(valley_drive
    PRIVATE VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES=1)
endif()

if (VALLEY_DRIVE_USE_FASTCDR)
  target_link_libraries(valley_drive PRIVATE fastcdr)
  target_compile_definitions(valley_drive
    PRIVATE VALLEY_DRIVE_USE_FASTCDR=1)
endif()

if (MSVC)
  target_compile_options(valley_drive PRIVATE /W4 /utf-8)
else()
  target_compile_options(valley_drive PRIVATE -Wall -Wextra)
endif()

install(TARGETS valley_drive RUNTIME DESTINATION bin)
install(FILES topology.json topology_l3.json scenario.json scenario_l3.json verify_mcap.py DESTINATION conf)
install(PROGRAMS run_l3.sh DESTINATION conf)
