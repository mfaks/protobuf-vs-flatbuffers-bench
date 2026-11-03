#include "flatbuffers_serializer.h"
#include "telemetry_generated.h"

#include <vector>

namespace telemetry
{
    // Build a FlatBuffers buffer. Child tables must be created before parents.
    // Collect offsets for strings and children, then build vectors and root.
    std::string serialize_flatbuffers(const TelemetryBatch& batch, std::size_t initial_size)
    {
        ::flatbuffers::FlatBufferBuilder builder(initial_size);
        const auto service_name = builder.CreateString(batch.service_name);
        std::vector<::flatbuffers::Offset<flatbuffers::Metric>> metrics;
        metrics.reserve(batch.metrics.size());

        for (const auto& metric : batch.metrics)
        {
            const auto name = builder.CreateString(metric.name);
            std::vector<::flatbuffers::Offset<flatbuffers::Attribute>> attributes;
            attributes.reserve(metric.attributes.size());

            for (const auto& attribute : metric.attributes)
            {
                const auto key = builder.CreateString(attribute.key);
                const auto value = builder.CreateString(attribute.value);

                attributes.push_back(flatbuffers::CreateAttribute(builder, key, value));
            }

            const auto attributes_vector = builder.CreateVector(attributes);
            metrics.push_back(flatbuffers::CreateMetric(builder, name, metric.value, attributes_vector));
        }

        std::vector<::flatbuffers::Offset<flatbuffers::Log>> logs;
        logs.reserve(batch.logs.size());

        for (const auto& log : batch.logs)
        {
            const auto timestamp = log.timestamp;
            // The domain enum and the FlatBuffers enum share the same numeric values, so the cast is safe.
            const auto severity = static_cast<flatbuffers::Severity>(log.severity);
            const auto message = builder.CreateString(log.message);

            std::vector<::flatbuffers::Offset<flatbuffers::Attribute>> attributes;
            attributes.reserve(log.attributes.size());

            for (const auto& attribute : log.attributes)
            {
                const auto key = builder.CreateString(attribute.key);
                const auto value = builder.CreateString(attribute.value);

                attributes.push_back(flatbuffers::CreateAttribute(builder, key, value));
            }

            const auto attributes_vector = builder.CreateVector(attributes);
            logs.push_back(flatbuffers::CreateLog(builder, timestamp, severity, message, attributes_vector));
        }

        const auto metrics_vector = builder.CreateVector(metrics);
        const auto logs_vector = builder.CreateVector(logs);
        const auto root = flatbuffers::CreateTelemetryBatch(
            builder, batch.batch_id, service_name, batch.timestamp, metrics_vector, logs_vector
        );
        builder.Finish(root);

        // The returned string owns a copy because the builder releases its buffer at function exit.
        return std::string(reinterpret_cast<const char*>(builder.GetBufferPointer()), builder.GetSize());
    }
} // namespace telemetry
