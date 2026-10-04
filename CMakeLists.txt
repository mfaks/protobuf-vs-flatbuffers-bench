# Require CMake 3.28 or newer.
cmake_minimum_required(VERSION 3.28)

# Name the project and enable C++.
project(TelemetryBenchmark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20) # Select C++20.
set(CMAKE_CXX_STANDARD_REQUIRED ON) # Require the specified C++ standard.
set(CMAKE_CXX_EXTENSIONS OFF) # Use standard C++ mode instead of extensions specific to the compiler.

# Load the installed Protobuf package's targets and code generation helper.
find_package(Protobuf CONFIG REQUIRED)

# Build pinned dependencies from source as part of this project.
include(FetchContent)
set(FLATBUFFERS_INSTALL OFF CACHE BOOL "Install FlatBuffers")
FetchContent_Declare(flatbuffers
    GIT_REPOSITORY https://github.com/google/flatbuffers.git
    GIT_TAG v25.12.19
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(flatbuffers)

# Only consume the benchmark libraries; disable their tests and install rules.
set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.5
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(googlebenchmark)

# Compile common code once, then link it into both executables.
add_library(telemetry_core STATIC
    schemas/telemetry.proto
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    src/telemetry/telemetry_generator.cpp
    src/telemetry/telemetry_processing.cpp
    src/serialization/protobuf_serializer.cpp
    src/serialization/flatbuffers_serializer.cpp
)

# Generate Protobuf sources once and compile them into the core library.
protobuf_generate(TARGET telemetry_core APPEND_PATH)

# FlatBuffers generates a header only. Regenerate it when the schema changes.
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs" flatc
    COMMENT "Generating C++ from telemetry.fbs"
    VERBATIM
)

# PUBLIC exposes these include paths to executables linking telemetry_core.
target_include_directories(telemetry_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

# Consumers also read generated types, so propagate their dependencies.
target_link_libraries(telemetry_core PUBLIC
    protobuf::libprotobuf
    flatbuffers
)

# Correctness checks retain the entry point defined in main.cpp.
add_executable(telemetry_benchmark main.cpp)
target_link_libraries(telemetry_benchmark PRIVATE telemetry_core)

# Keep registrations directly in the executable; benchmark_main supplies main().
add_executable(telemetry_benchmarks benchmarks/serialization_benchmark.cpp benchmarks/access_benchmark.cpp)
target_link_libraries(telemetry_benchmarks PRIVATE
    telemetry_core
    benchmark::benchmark_main
)