#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <string>
#include <cstdint>
#include <vector>

// Shared telemetry model. Numbers default to zero and severity defaults to SEVERITY_UNSPECIFIED.
namespace telemetry
{
    struct Attribute
    {
        std::string key;
        std::string value;
    };

    struct Metric
    {
        std::string name;
        double value{};
        std::vector<Attribute> attributes;
    };

    // A scoped enum keeps enumerator names within Severity and prevents implicit conversion to integers.
    enum class Severity
    {
        SEVERITY_UNSPECIFIED = 0,
        SEVERITY_DEBUG = 1,
        SEVERITY_INFO = 2,
        SEVERITY_WARN = 3,
        SEVERITY_ERROR = 4,
    };

    struct Log
    {
        std::uint64_t timestamp{};
        Severity severity{Severity::SEVERITY_UNSPECIFIED};
        std::string message;
        std::vector<Attribute> attributes;
    };

    struct TelemetryBatch
    {
        std::uint64_t batch_id{};
        std::string service_name;
        std::uint64_t timestamp{};
        std::vector<Metric> metrics;
        std::vector<Log> logs;
    };
}

#endif // TELEMETRY_H
