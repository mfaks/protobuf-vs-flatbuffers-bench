#ifndef TELEMETRY_GENERATOR_H
#define TELEMETRY_GENERATOR_H

#include "telemetry/telemetry.h"
#include <cstddef>

namespace telemetry
{
    // Generate reproducible metrics and logs with timestamps in Unix seconds.
    TelemetryBatch generate_batch(std::size_t metric_count, std::size_t log_count);
}

#endif // TELEMETRY_GENERATOR_H
