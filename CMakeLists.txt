# Require CMake 3.28 or newer for EXCLUDE_FROM_ALL in FetchContent_Declare.
cmake_minimum_required(VERSION 3.28)
project(TelemetryBenchmark LANGUAGES CXX)

# Require C++20 without compiler extensions.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Default to Release build.
set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)

# Use the Protobuf to obtain protobuf_generate.
find_package(Protobuf CONFIG REQUIRED)

# Download and build the dependencies at pinned versions.
include(FetchContent)

# Disable dependency tests and install rules not required.
set(FLATBUFFERS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FLATBUFFERS_INSTALL OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)

# Disable optional httplib TLS and compression support for a consistent build.
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)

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
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(flatbuffers googlebenchmark httplib nlohmann_json)

# FlatBuffers only generates a header so rebuild it when the schema changes.
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs" flatc
    COMMENT "Generating C++ from telemetry.fbs"
    VERBATIM
)

# Create a static library that is built once and linked into each executable.
add_library(telemetry_core STATIC
    schemas/telemetry.proto
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    src/telemetry/telemetry_generator.cpp
    src/telemetry/telemetry_processing.cpp
    src/serialization/protobuf_serializer.cpp
    src/serialization/flatbuffers_serializer.cpp
)

# Generate C++ from telemetry.proto and add it to telemetry_core.
protobuf_generate(TARGET telemetry_core APPEND_PATH)

# Anything linking telemetry_core can include headers from src/ and the generated headers.
target_include_directories(telemetry_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

# The generated headers need Protobuf and FlatBuffers so pass them on to anything that links telemetry_core.
target_link_libraries(telemetry_core PUBLIC
    protobuf::libprotobuf
    flatbuffers
)

# Runs correctness checks from main.cpp
add_executable(telemetry_benchmark main.cpp)
target_link_libraries(telemetry_benchmark PRIVATE telemetry_core)

# Compile benchmark source files directly into the benchmark executable.
add_executable(telemetry_benchmarks
    benchmarks/serialization_benchmark.cpp
    benchmarks/access_benchmark.cpp
)
target_link_libraries(telemetry_benchmarks PRIVATE
    telemetry_core
    benchmark::benchmark_main
)

# HTTP ingestion server that receives and processes telemetry.
add_executable(telemetry_server src/server/main.cpp)
target_link_libraries(telemetry_server PRIVATE
    telemetry_core
    httplib::httplib
    nlohmann_json::nlohmann_json
)

# Client that checks both ingestion endpoints.
add_executable(telemetry_client src/client/main.cpp)
target_link_libraries(telemetry_client PRIVATE
    telemetry_core
    httplib::httplib
    nlohmann_json::nlohmann_json
)
