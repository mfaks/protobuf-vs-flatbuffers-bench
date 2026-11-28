cmake_minimum_required(VERSION 3.28)
project(TelemetryBenchmark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Prefer Protobuf's own CMake config. It links the Abseil libraries that Debug builds need.
# Older packages without a config (such as Ubuntu's) fall back to the CMake module.
find_package(Protobuf CONFIG)
if(NOT Protobuf_FOUND)
    find_package(Protobuf REQUIRED)
endif()

include(FetchContent)

set(FLATBUFFERS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FLATBUFFERS_INSTALL OFF CACHE BOOL "" FORCE)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(flatbuffers
    GIT_REPOSITORY https://github.com/google/flatbuffers.git
    GIT_TAG v25.12.19
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)

FetchContent_Declare(googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.5
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(flatbuffers googlebenchmark)

add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs" flatc
    COMMENT "Generating C++ from telemetry.fbs"
    VERBATIM
)

add_library(telemetry_core STATIC
    schemas/telemetry.proto
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    src/telemetry/telemetry_generator.cpp
    src/telemetry/telemetry_processing.cpp
    src/serialization/protobuf_serializer.cpp
    src/serialization/flatbuffers_serializer.cpp
)

protobuf_generate(TARGET telemetry_core APPEND_PATH)

target_include_directories(telemetry_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(telemetry_core PUBLIC
    protobuf::libprotobuf
    flatbuffers
)

add_executable(telemetry_benchmark main.cpp)
target_link_libraries(telemetry_benchmark PRIVATE telemetry_core)

add_executable(telemetry_benchmarks
    benchmarks/serialization_benchmark.cpp
    benchmarks/access_benchmark.cpp
)
target_link_libraries(telemetry_benchmarks PRIVATE
    telemetry_core
    benchmark::benchmark_main
)
