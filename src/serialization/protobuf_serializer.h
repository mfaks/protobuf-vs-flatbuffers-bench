#ifndef PROTOBUF_SERIALIZER_H
#define PROTOBUF_SERIALIZER_H

#include "telemetry/telemetry.h"
#include <string>

namespace telemetry {
    // Return Protobuf binary bytes; throw std::runtime_error if serialization fails.
    std::string serialize_protobuf(const TelemetryBatch& batch);
}

#endif // PROTOBUF_SERIALIZER_H