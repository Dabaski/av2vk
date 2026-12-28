cmake_minimum_required(VERSION 3.21)
project(av2vk VERSION 0.0.1 LANGUAGES CXX)

# AV2 encoder accelerated with Vulkan compute.
# Rules and target: see AGENTS.md. Correctness first; speed later.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/CMakeLists.txt")
  add_subdirectory(src)
endif()
add_subdirectory(tests)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/golden_gen/CMakeLists.txt")
  add_subdirectory(tools/golden_gen)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/bench/CMakeLists.txt")
  add_subdirectory(tools/bench)
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/cli/CMakeLists.txt")
  add_subdirectory(tools/cli)
endif()
