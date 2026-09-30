#ifndef FLATBUFFERS_SERIALIZER_H
#define FLATBUFFERS_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <string>

namespace telemetry
{
    // Return Flatbuffers binary bytes.
    std::string serialize_flatbuffers(const TelemetryBatch &batch);
}

#endif // FLATBUFFERS_SERIALIZER_H