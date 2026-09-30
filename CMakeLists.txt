# Require CMake 3.28 or newer.
cmake_minimum_required(VERSION 3.28)

# Name the project and enable C++.
project(TelemetryBenchmark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20) # Select C++20.
set(CMAKE_CXX_STANDARD_REQUIRED ON) # Require the specified C++ standard.
set(CMAKE_CXX_EXTENSIONS OFF) # Use standard C++ mode instead of extensions specific to the compiler.

# Load the installed Protobuf package's targets and code generation helper.
find_package(Protobuf CONFIG REQUIRED)

# FlatBuffers documentation recommends building it with it the project for CMake.
include(FetchContent)
set(FLATBUFFERS_INSTALL OFF CACHE BOOL "Install FlatBuffers")
FetchContent_Declare(flatbuffers
    GIT_REPOSITORY https://github.com/google/flatbuffers.git
    GIT_TAG v25.12.19
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(flatbuffers)

add_executable(telemetry_benchmark
    main.cpp
    schemas/telemetry.proto
    "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    src/telemetry/telemetry_generator.cpp
    src/serialization/protobuf_serializer.cpp
    src/serialization/flatbuffers_serializer.cpp
)

# Add the Protobuf generated header and .cc file to the target,
protobuf_generate(TARGET telemetry_benchmark APPEND_PATH)

# FlatBuffers generates a header only. Regenerate it when the schema changes.
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/telemetry_generated.h"
    COMMAND flatc --cpp -o "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/schemas/telemetry.fbs" flatc
    COMMENT "Generating C++ from telemetry.fbs"
    VERBATIM
)

# Add source headers and generated headers to the header search paths.
target_include_directories(telemetry_benchmark PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_BINARY_DIR}"
)

# Link the executable with Protobuf and FlatBuffers.
target_link_libraries(telemetry_benchmark PRIVATE protobuf::libprotobuf flatbuffers)