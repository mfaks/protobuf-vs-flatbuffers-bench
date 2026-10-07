#ifndef PROTOBUF_SERIALIZER_H
#define PROTOBUF_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <string>

namespace telemetry
{
    std::string serialize_protobuf(const TelemetryBatch& batch);
} // namespace telemetry

#endif
