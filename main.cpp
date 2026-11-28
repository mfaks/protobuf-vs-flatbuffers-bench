#include "serialization/flatbuffers_serializer.h"
#include "serialization/protobuf_serializer.h"
#include "telemetry.pb.h"
#include "telemetry/telemetry_generator.h"
#include "telemetry/telemetry_processing.h"
#include "telemetry_generated.h"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    template <typename ProtobufRecord, typename FlatbuffersAttributes>
    bool check_attributes(
        const std::vector<telemetry::Attribute>& original,
        const ProtobufRecord& protobuf_record,
        const FlatbuffersAttributes* flatbuffers_attributes,
        const char* record_kind,
        std::size_t record_index
    )
    {
        for (std::size_t j = 0; j < original.size(); j++)
        {
            const auto& original_attribute = original[j];
            const auto& protobuf_attribute = protobuf_record.attributes(static_cast<int>(j));
            const auto* flatbuffers_attribute = flatbuffers_attributes->Get(static_cast<flatbuffers::uoffset_t>(j));

            if (protobuf_attribute.key() != original_attribute.key ||
                protobuf_attribute.value() != original_attribute.value)
            {
                std::cerr << "Protobuf attribute mismatch in " << record_kind << " " << record_index << " at index "
                          << j << '\n';
                return false;
            }

            if (!flatbuffers_attribute || !flatbuffers_attribute->key() ||
                flatbuffers_attribute->key()->str() != original_attribute.key || !flatbuffers_attribute->value() ||
                flatbuffers_attribute->value()->str() != original_attribute.value)
            {
                std::cerr << "FlatBuffers attribute mismatch in " << record_kind << " " << record_index << " at index "
                          << j << '\n';
                return false;
            }
        }
        return true;
    }
} // namespace

// Equal summary totals do not prove that the batches match.
bool check_batch(std::size_t metric_count, std::size_t log_count)
{
    const auto batch = telemetry::generate_batch(metric_count, log_count);

    const auto encoded_protobuf = telemetry::serialize_protobuf(batch);
    if (telemetry::serialize_protobuf(batch, true) != encoded_protobuf)
    {
        std::cerr << "Protobuf arena encode differs from the default encode\n";
        return false;
    }
    const auto encoded_flatbuffers = telemetry::serialize_flatbuffers(batch);

    telemetry::protobuf::TelemetryBatch decoded_protobuf;
    if (!decoded_protobuf.ParseFromString(encoded_protobuf))
    {
        std::cerr << "Failed to parse Protobuf batch\n";
        return false;
    }

    flatbuffers::Verifier flatbuffers_verifier(
        reinterpret_cast<const std::uint8_t*>(encoded_flatbuffers.data()), encoded_flatbuffers.size()
    );
    if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(flatbuffers_verifier))
    {
        std::cerr << "Invalid FlatBuffers buffer\n";
        return false;
    }

    // FlatBuffers Get functions return pointers into the buffer.
    // The owning string must remain valid for the lifetime of any view.
    const auto* flatbuffers_view = telemetry::flatbuffers::GetTelemetryBatch(encoded_flatbuffers.data());

    const auto expected = telemetry::process_batch(batch);
    if (telemetry::process_batch(decoded_protobuf) != expected ||
        telemetry::process_batch(*flatbuffers_view) != expected)
    {
        std::cerr << "Processing summary does not match the original batch\n";
        return false;
    }

    if (decoded_protobuf.batch_id() != batch.batch_id || decoded_protobuf.service_name() != batch.service_name ||
        decoded_protobuf.timestamp() != batch.timestamp ||
        static_cast<std::size_t>(decoded_protobuf.metrics_size()) != batch.metrics.size() ||
        static_cast<std::size_t>(decoded_protobuf.logs_size()) != batch.logs.size())
    {
        std::cerr << "Protobuf batch does not match the original\n";
        return false;
    }

    // FlatBuffers strings and vectors can be null even when the buffer structure is valid.
    if (flatbuffers_view->batch_id() != batch.batch_id || !flatbuffers_view->service_name() ||
        flatbuffers_view->service_name()->str() != batch.service_name ||
        flatbuffers_view->timestamp() != batch.timestamp || !flatbuffers_view->metrics() ||
        flatbuffers_view->metrics()->size() != batch.metrics.size() || !flatbuffers_view->logs() ||
        flatbuffers_view->logs()->size() != batch.logs.size())
    {
        std::cerr << "FlatBuffers batch does not match the original\n";
        return false;
    }

    for (std::size_t i = 0; i < batch.metrics.size(); i++)
    {
        const auto& original = batch.metrics[i];

        const auto& protobuf_metric = decoded_protobuf.metrics(static_cast<int>(i));

        const auto* flatbuffers_metric = flatbuffers_view->metrics()->Get(static_cast<flatbuffers::uoffset_t>(i));

        if (protobuf_metric.name() != original.name || protobuf_metric.value() != original.value ||
            static_cast<std::size_t>(protobuf_metric.attributes_size()) != original.attributes.size())
        {
            std::cerr << "Protobuf metric mismatch at index " << i << '\n';
            return false;
        }

        if (!flatbuffers_metric || !flatbuffers_metric->name() || flatbuffers_metric->name()->str() != original.name ||
            flatbuffers_metric->value() != original.value || !flatbuffers_metric->attributes() ||
            flatbuffers_metric->attributes()->size() != original.attributes.size())
        {
            std::cerr << "FlatBuffers metric mismatch at index " << i << '\n';
            return false;
        }

        if (!check_attributes(original.attributes, protobuf_metric, flatbuffers_metric->attributes(), "metric", i))
        {
            return false;
        }
    }

    for (std::size_t i = 0; i < batch.logs.size(); i++)
    {
        const auto& original = batch.logs[i];
        const auto& protobuf_log = decoded_protobuf.logs(static_cast<int>(i));
        const auto* flatbuffers_log = flatbuffers_view->logs()->Get(static_cast<flatbuffers::uoffset_t>(i));

        if (protobuf_log.timestamp() != original.timestamp || protobuf_log.message() != original.message ||
            protobuf_log.severity() != static_cast<telemetry::protobuf::Severity>(original.severity) ||
            static_cast<std::size_t>(protobuf_log.attributes_size()) != original.attributes.size())
        {
            std::cerr << "Protobuf log mismatch at index " << i << '\n';
            return false;
        }

        if (!flatbuffers_log || flatbuffers_log->timestamp() != original.timestamp || !flatbuffers_log->message() ||
            flatbuffers_log->message()->str() != original.message ||
            flatbuffers_log->severity() != static_cast<telemetry::flatbuffers::Severity>(original.severity) ||
            !flatbuffers_log->attributes() || flatbuffers_log->attributes()->size() != original.attributes.size())
        {
            std::cerr << "FlatBuffers log mismatch at index " << i << '\n';
            return false;
        }

        if (!check_attributes(original.attributes, protobuf_log, flatbuffers_log->attributes(), "log", i))
        {
            return false;
        }
    }

    return true;
}

bool protobuf_accepts(const std::string& bytes)
{
    telemetry::protobuf::TelemetryBatch batch;
    return batch.ParseFromString(bytes);
}

bool flatbuffers_accepts(const std::string& bytes)
{
    flatbuffers::Verifier verifier(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
    return telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier);
}

struct MalformedPayload
{
    bool (*accepts)(const std::string&);
    std::string bytes;
    const char* description;
};

bool check_rejects_malformed()
{
    const MalformedPayload payloads[] = {
        {protobuf_accepts, std::string(1, '\0'), "Protobuf field tag zero"},
        {protobuf_accepts, std::string("\x12\x05x", 3), "Protobuf string length prefix of 5 with 1 byte left"},
        {flatbuffers_accepts, std::string(8, '\xff'), "FlatBuffers root offset past the end of the buffer"},
        {flatbuffers_accepts, telemetry::serialize_flatbuffers(telemetry::generate_batch(1, 0)).substr(0, 3),
         "FlatBuffers buffer truncated to 3 bytes"},
    };
    for (const auto& payload : payloads)
    {
        if (payload.accepts(payload.bytes))
        {
            std::cerr << "Accepted malformed input: " << payload.description << '\n';
            return false;
        }
    }
    return true;
}

int main()
{
    if (!check_batch(1, 0) || !check_batch(10, 10) || !check_batch(100, 500) || !check_batch(1000, 5000) ||
        !check_batch(0, 0) || !check_batch(10, 0) || !check_batch(0, 10) || !check_rejects_malformed())
    {
        return 1;
    }

    // Release Protobuf global allocations so Valgrind does not report them as leaks.
    google::protobuf::ShutdownProtobufLibrary();

    return 0;
}
