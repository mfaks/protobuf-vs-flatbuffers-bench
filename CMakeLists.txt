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

# Disable tests and installation for all fetched dependencies.
# This keeps build time short and prevents installation of third-party files.
set(FLATBUFFERS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FLATBUFFERS_INSTALL OFF CACHE BOOL "" FORCE)

set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)

# Disable optional TLS and compression features in httplib.
# This produces consistent builds on all machines.
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)

# The telemetry server uses only core counters and histograms from prometheus-cpp.
# Disable the pull server, push server, compression, and third-party libraries.
set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(ENABLE_PULL OFF CACHE BOOL "" FORCE)
set(ENABLE_PUSH OFF CACHE BOOL "" FORCE)
set(ENABLE_COMPRESSION OFF CACHE BOOL "" FORCE)
set(USE_THIRDPARTY_LIBRARIES OFF CACHE BOOL "" FORCE)
set(GENERATE_PKGCONFIG OFF CACHE BOOL "" FORCE)

# Disable tests and installation for nlohmann/json.
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)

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

FetchContent_Declare(httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.59.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)

FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)

FetchContent_Declare(prometheus_cpp
    GIT_REPOSITORY https://github.com/jupp0r/prometheus-cpp.git
    GIT_TAG v1.3.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(flatbuffers googlebenchmark httplib nlohmann_json prometheus_cpp)

# Generate the C++ header from the FlatBuffers schema.
# The core library requires this file at build time.
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs" flatc
    COMMENT "Generating C++ from telemetry.fbs"
    VERBATIM
)

# Build the core library.
# It implements the telemetry model and both Protobuf and FlatBuffers serializers.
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

# Export the public dependencies so that users of the library
# receive the headers they need from Protobuf and FlatBuffers.
target_link_libraries(telemetry_core PUBLIC
    protobuf::libprotobuf
    flatbuffers
)

# Build the correctness checker and the performance benchmarks.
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

# Build the server and client applications.
add_executable(telemetry_server src/server/main.cpp)
target_link_libraries(telemetry_server PRIVATE
    telemetry_core
    httplib::httplib
    nlohmann_json::nlohmann_json
    prometheus-cpp::core
)

add_executable(telemetry_client src/client/main.cpp)
target_link_libraries(telemetry_client PRIVATE
    telemetry_core
    httplib::httplib
    nlohmann_json::nlohmann_json
)
