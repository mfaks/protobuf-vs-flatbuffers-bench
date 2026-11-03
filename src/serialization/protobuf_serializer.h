#ifndef PROTOBUF_SERIALIZER_H
#define PROTOBUF_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <string>

namespace telemetry
{
    // Benchmarks compare serialization with and without an arena.
    std::string serialize_protobuf(const TelemetryBatch& batch, bool use_arena = false);
} // namespace telemetry

#endif
