#ifndef TELEMETRY_GENERATOR_H
#define TELEMETRY_GENERATOR_H

#include "telemetry/telemetry.h"
#include <cstddef>

namespace telemetry
{
    // Timestamps use Unix seconds.
    TelemetryBatch generate_batch(std::size_t metric_count, std::size_t log_count);
} // namespace telemetry

#endif
