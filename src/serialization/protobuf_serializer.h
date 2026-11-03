#ifndef PROTOBUF_SERIALIZER_H
#define PROTOBUF_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <string>

namespace telemetry
{
    // use_arena=true allocates the temporary message in a Protobuf arena. The output bytes are the same.
    std::string serialize_protobuf(const TelemetryBatch& batch, bool use_arena = false);
} // namespace telemetry

#endif
