#ifndef TELEMETRY_GENERATOR_H
#define TELEMETRY_GENERATOR_H

// Initialize scalar fields with {} or an explicit default to avoid creating records that contain uninitialized values.

#include <string>
#include <vector>

#include <cstdint>
#include <cstddef>

namespace telemetry {
    struct Attribute {
        std::string key;
        std::string value;
    };

    struct Metric {
        std::string name;
        double value{};
        std::vector<Attribute> attributes;
    };

    // A scoped enum keeps names within Severity and prevents implicit integer conversion.
    enum class Severity {
        SEVERITY_UNSPECIFIED = 0,
        SEVERITY_DEBUG = 1,
        SEVERITY_INFO = 2,
        SEVERITY_WARN = 3,
        SEVERITY_ERROR = 4,
    };

    struct Log {
        std::uint64_t timestamp{};
        Severity severity{Severity::SEVERITY_UNSPECIFIED};
        std::string message;
        std::vector<Attribute> attributes;
    };

    struct TelemetryBatch {
        std::uint64_t batch_id{};
        std::string service_name;
        std::uint64_t timestamp{};
        std::vector<Metric> metrics;
        std::vector<Log> logs;
    };

    // Generate reproducible metrics and logs with timestamps in Unix seconds.
    TelemetryBatch generate_batch(
        std::size_t metric_count,
        std::size_t log_count
    );
}

#endif // TELEMETRY_GENERATOR_H