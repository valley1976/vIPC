# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).

cmake_minimum_required(VERSION 3.20)
project(valley_beginner_examples LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(ipc CONFIG REQUIRED)
find_package(exec CONFIG REQUIRED)

add_executable(shared_pool_demo shared_pool_demo.cpp)
target_link_libraries(shared_pool_demo PRIVATE valley::ipc)

add_executable(cyclic_task_demo cyclic_task_demo.cpp)
target_link_libraries(cyclic_task_demo PRIVATE valley::exec)

add_executable(workset_demo workset_demo.cpp)
target_link_libraries(workset_demo PRIVATE valley::exec)

add_executable(shared_region_demo shared_region_demo.cpp)
target_link_libraries(shared_region_demo PRIVATE valley::exec)

foreach (target shared_pool_demo cyclic_task_demo workset_demo shared_region_demo)
  if (MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra)
  endif()
endforeach()

# 拓扑复制到构建目录，方便就地运行 demo
foreach (topology topology_workset.json topology_shared.json)
  configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/${topology}
    ${CMAKE_CURRENT_BINARY_DIR}/${topology}
    COPYONLY)
endforeach()
