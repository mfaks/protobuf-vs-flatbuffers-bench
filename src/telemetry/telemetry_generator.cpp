#include "telemetry_generator.h"

namespace telemetry
{
    TelemetryBatch generate_batch(std::size_t metric_count, std::size_t log_count)
    {
        TelemetryBatch batch{};
        batch.batch_id = 1;
        batch.service_name = "benchmark-service";
        batch.timestamp = 1767225600; // January 1, 2026, 00:00:00 UTC.

        // Reserve space for metrics to avoid reallocations while filling the batch.
        batch.metrics.reserve(metric_count);
        for (std::size_t i = 0; i < metric_count; i++)
        {
            Metric metric{};
            metric.name = "metric_" + std::to_string(i);
            metric.value = static_cast<double>(i);
            metric.attributes.push_back({"host", "benchmark-host"});
            batch.metrics.push_back(metric);
        }

        // Reserve space for logs to avoid reallocations while filling the batch.
        batch.logs.reserve(log_count);
        for (std::size_t i = 0; i < log_count; i++)
        {
            Log log{};
            log.timestamp = batch.timestamp + i;
            log.severity = Severity::SEVERITY_INFO;
            log.message = "Log message " + std::to_string(i);
            log.attributes.push_back({"host", "benchmark-host"});
            batch.logs.push_back(log);
        }

        return batch;
    }
}
