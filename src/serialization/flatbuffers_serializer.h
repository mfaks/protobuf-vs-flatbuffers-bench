#ifndef FLATBUFFERS_SERIALIZER_H
#define FLATBUFFERS_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <cstddef>
#include <string>

namespace telemetry
{
    // initial_size is the first buffer size of the builder. The builder grows the buffer when it is full.
    std::string serialize_flatbuffers(const TelemetryBatch& batch, std::size_t initial_size = 1024);
} // namespace telemetry

#endif
