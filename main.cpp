#include "telemetry/telemetry_generator.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"
#include "telemetry.pb.h"
#include "telemetry_generated.h"

#include <cstddef>
#include <cstdint>
#include <iostream>

int main()
{
    // Generate one metric and one log.
    const auto batch = telemetry::generate_batch(1, 1);

    // Serialize the batch as Protobuf.
    const auto encoded_protobuf = telemetry::serialize_protobuf(batch);

    // Serialize the batch as FlatBuffers.
    const auto encoded_flatbuffers = telemetry::serialize_flatbuffers(batch);

    // Parse the Protobuf buffer.
    telemetry::protobuf::TelemetryBatch decoded_protobuf;
    if (!decoded_protobuf.ParseFromString(encoded_protobuf))
    {
        std::cerr << "Failed to parse Protobuf batch\n";
        return 1;
    }

    // Verify the FlatBuffers buffer before reading it.
    flatbuffers::Verifier flatbuffers_verifier(reinterpret_cast<const std::uint8_t *>(encoded_flatbuffers.data()), encoded_flatbuffers.size());
    if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(flatbuffers_verifier))
    {
        std::cerr << "Invalid FlatBuffers buffer\n";
        return 1;
    }

    // This view points into encoded_flatbuffers
    const auto *flatbuffers_view = telemetry::flatbuffers::GetTelemetryBatch(encoded_flatbuffers.data());

    // Check metadata and record counts for both formats.
    // Note: Protobuf counts are int so they are cast to match C++ vectors' size type.
    if (decoded_protobuf.batch_id() != batch.batch_id ||
        decoded_protobuf.service_name() != batch.service_name ||
        decoded_protobuf.timestamp() != batch.timestamp ||
        static_cast<std::size_t>(decoded_protobuf.metrics_size()) != batch.metrics.size() ||
        static_cast<std::size_t>(decoded_protobuf.logs_size()) != batch.logs.size())
    {
        std::cerr << "Protobuf batch does not match the original\n";
        return 1;
    }

    // In the flatbuffer Optional strings and vectors can be null even in a structurally valid buffer.
    if (flatbuffers_view->batch_id() != batch.batch_id ||
        !flatbuffers_view->service_name() ||
        flatbuffers_view->service_name()->str() != batch.service_name ||
        flatbuffers_view->timestamp() != batch.timestamp ||
        !flatbuffers_view->metrics() ||
        flatbuffers_view->metrics()->size() != batch.metrics.size() ||
        !flatbuffers_view->logs() ||
        flatbuffers_view->logs()->size() != batch.logs.size())
    {
        std::cerr << "FlatBuffers batch does not match the original\n";
        return 1;
    }

    // Check metrics and their attributes.
    for (std::size_t i = 0; i < batch.metrics.size(); i++)
    {
        const auto &original = batch.metrics[i];

        // Each API takes its own index type: int for Protobuf, uoffset_t for FlatBuffers.
        const auto &protobuf_metric = decoded_protobuf.metrics(static_cast<int>(i));

        // Get() follows the stored offset to the metric inside the buffer.
        const auto *flatbuffers_metric = flatbuffers_view->metrics()->Get(static_cast<flatbuffers::uoffset_t>(i));

        // Check Protobuf metric fields and attribute count against the original.
        if (protobuf_metric.name() != original.name ||
            protobuf_metric.value() != original.value ||
            static_cast<std::size_t>(protobuf_metric.attributes_size()) != original.attributes.size())
        {
            std::cerr << "Protobuf metric mismatch at index " << i << '\n';
            return 1;
        }

        // Check FlatBuffers metric fields and attribute count.
        if (!flatbuffers_metric ||
            !flatbuffers_metric->name() || flatbuffers_metric->name()->str() != original.name ||
            flatbuffers_metric->value() != original.value ||
            !flatbuffers_metric->attributes() ||
            flatbuffers_metric->attributes()->size() != original.attributes.size())
        {
            std::cerr << "FlatBuffers metric mismatch at index " << i << '\n';
            return 1;
        }

        // Compare each metric attribute against the original in both formats.
        for (std::size_t j = 0; j < original.attributes.size(); j++)
        {
            const auto &original_attribute = original.attributes[j];
            const auto &protobuf_attribute = protobuf_metric.attributes(static_cast<int>(j));
            const auto *flatbuffers_attribute = flatbuffers_metric->attributes()->Get(static_cast<flatbuffers::uoffset_t>(j));

            if (protobuf_attribute.key() != original_attribute.key ||
                protobuf_attribute.value() != original_attribute.value)
            {
                std::cerr << "Protobuf attribute mismatch in metric " << i << " at index " << j << '\n';
                return 1;
            }

            if (!flatbuffers_attribute ||
                !flatbuffers_attribute->key() ||
                flatbuffers_attribute->key()->str() != original_attribute.key ||
                !flatbuffers_attribute->value() ||
                flatbuffers_attribute->value()->str() != original_attribute.value)
            {
                std::cerr << "FlatBuffers attribute mismatch in metric " << i << " at index " << j << '\n';
                return 1;
            }
        }
    }

    // Check logs and their attributes.
    for (std::size_t i = 0; i < batch.logs.size(); i++)
    {
        const auto &original = batch.logs[i];
        const auto &protobuf_log = decoded_protobuf.logs(static_cast<int>(i));
        const auto *flatbuffers_log = flatbuffers_view->logs()->Get(static_cast<flatbuffers::uoffset_t>(i));

        // Check Protobuf log fields and attribute count against the original.
        if (protobuf_log.timestamp() != original.timestamp ||
            protobuf_log.message() != original.message ||
            protobuf_log.severity() != static_cast<telemetry::protobuf::Severity>(original.severity) ||
            static_cast<std::size_t>(protobuf_log.attributes_size()) != original.attributes.size())
        {
            std::cerr << "Protobuf log mismatch at index " << i << '\n';
            return 1;
        }

        // Check FlatBuffers log fields and attribute count.
        if (!flatbuffers_log ||
            flatbuffers_log->timestamp() != original.timestamp ||
            !flatbuffers_log->message() || flatbuffers_log->message()->str() != original.message ||
            flatbuffers_log->severity() != static_cast<telemetry::flatbuffers::Severity>(original.severity) ||
            !flatbuffers_log->attributes() ||
            flatbuffers_log->attributes()->size() != original.attributes.size())
        {
            std::cerr << "FlatBuffers log mismatch at index " << i << '\n';
            return 1;
        }

        // Compare each log attribute against the original in both formats.
        for (std::size_t j = 0; j < original.attributes.size(); j++)
        {
            const auto &original_attribute = original.attributes[j];
            const auto &protobuf_attribute = protobuf_log.attributes(static_cast<int>(j));
            const auto *flatbuffers_attribute = flatbuffers_log->attributes()->Get(static_cast<flatbuffers::uoffset_t>(j));

            if (protobuf_attribute.key() != original_attribute.key ||
                protobuf_attribute.value() != original_attribute.value)
            {
                std::cerr << "Protobuf attribute mismatch in log " << i << " at index " << j << '\n';
                return 1;
            }

            if (!flatbuffers_attribute ||
                !flatbuffers_attribute->key() ||
                flatbuffers_attribute->key()->str() != original_attribute.key ||
                !flatbuffers_attribute->value() ||
                flatbuffers_attribute->value()->str() != original_attribute.value)
            {
                std::cerr << "FlatBuffers attribute mismatch in log " << i << " at index " << j << '\n';
                return 1;
            }
        }
    }

    // Print payload sizes and record counts.
    std::cout << "Protobuf encoded size: " << encoded_protobuf.size() << " bytes\n";
    std::cout << "FlatBuffers encoded size: " << encoded_flatbuffers.size() << " bytes\n";
    std::cout << "Protobuf decoded: metrics=" << decoded_protobuf.metrics_size()<< ", logs=" << decoded_protobuf.logs_size() << '\n';
    std::cout << "FlatBuffers read: metrics=" << flatbuffers_view->metrics()->size() << ", logs=" << flatbuffers_view->logs()->size() << '\n';

    return 0;
}