#include "flatbuffers_serializer.h"
#include "telemetry_generated.h"
#include "flatbuffers/flatbuffers.h"

#include <vector>

namespace telemetry
{
    // Convert the shared telemetry model into FlatBuffers binary bytes.
    std::string serialize_flatbuffers(const TelemetryBatch &batch)
    {
        // Create a builder to assemble the FlatBuffers binary buffer.
        ::flatbuffers::FlatBufferBuilder builder;

        const auto service_name = builder.CreateString(batch.service_name);

        // Build metrics and collect their offsets.
        std::vector<::flatbuffers::Offset<flatbuffers::Metric>> metrics;
        metrics.reserve(batch.metrics.size());

        for (const auto &metric : batch.metrics)
        {
            const auto name = builder.CreateString(metric.name);

            std::vector<::flatbuffers::Offset<flatbuffers::Attribute>> attributes;
            attributes.reserve(metric.attributes.size());

            for (const auto &attribute : metric.attributes)
            {
                const auto key = builder.CreateString(attribute.key);
                const auto value = builder.CreateString(attribute.value);

                attributes.push_back(flatbuffers::CreateAttribute(builder, key, value));
            }

            const auto attributes_vector = builder.CreateVector(attributes);
            metrics.push_back(flatbuffers::CreateMetric(builder, name, metric.value, attributes_vector));
        }

        // Build logs and collect their offsets.
        std::vector<::flatbuffers::Offset<flatbuffers::Log>> logs;
        logs.reserve(batch.logs.size());

        for (const auto &log : batch.logs)
        {
            const auto timestamp = log.timestamp;
            const auto severity = static_cast<flatbuffers::Severity>(log.severity);
            const auto message = builder.CreateString(log.message);

            std::vector<::flatbuffers::Offset<flatbuffers::Attribute>> attributes;
            attributes.reserve(log.attributes.size());

            for (const auto &attribute : log.attributes)
            {
                const auto key = builder.CreateString(attribute.key);
                const auto value = builder.CreateString(attribute.value);
                attributes.push_back(flatbuffers::CreateAttribute(builder, key, value));
            }
            const auto attributes_vector = builder.CreateVector(attributes);
            logs.push_back(flatbuffers::CreateLog(builder, timestamp, severity, message, attributes_vector));
        }

        // Write the metric and log vectors into the buffer.
        const auto metrics_vector = builder.CreateVector(metrics);
        const auto logs_vector = builder.CreateVector(logs);

        // Build the root batch with the offsets from each vector.
        const auto root = flatbuffers::CreateTelemetryBatch(builder, batch.batch_id, service_name, batch.timestamp, metrics_vector, logs_vector);
        builder.Finish(root);

        // Copy the finished buffer into a string before the builder is destroyed.
        return std::string(reinterpret_cast<const char *>(builder.GetBufferPointer()), builder.GetSize());
    }
}
