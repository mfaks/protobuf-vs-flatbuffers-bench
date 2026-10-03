#include "workloads.h"
#include "telemetry/telemetry_generator.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"
#include "telemetry.pb.h"
#include "telemetry_generated.h"

#include <benchmark/benchmark.h>
#include <flatbuffers/verifier.h>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace
{
    // Store sums for correctness checks and to help prevent reads from being optimized away.
    struct ReadResult
    {
        std::uint64_t integer_sum = 0;
        void add(std::uint64_t field)
        {
            integer_sum += field;
        }

        double metric_sum = 0.0;
        void add_metric(double value)
        {
            metric_sum += value;
        }

        std::uint64_t string_byte_sum = 0;
        void add_text(std::string_view text)
        {
            add(text.size());
            for (unsigned char character : text)
            {
                string_byte_sum += character;
            }
        }

        // Compare read summaries outside timing with equality operator to check for differences in results.
        bool operator==(const ReadResult &) const = default;
    };

    // Read original telemetry before timing to calculate the expected summary.
    // Note: Full selects every field while partial reads select the batch ID and first metric value.
    template <bool Full>
    ReadResult read_batch(const telemetry::TelemetryBatch &batch)
    {
        ReadResult result;
        result.add(batch.batch_id);
        if constexpr (!Full)
        {
            // Use zero as the default value when the batch has no first metric to read.
            result.add_metric(batch.metrics.empty() ? 0.0 : batch.metrics.front().value);
        }
        else
        {
            result.add_text(batch.service_name);
            result.add(batch.timestamp);
            result.add(batch.metrics.size());
            for (const auto &metric : batch.metrics)
            {
                result.add_text(metric.name);
                result.add_metric(metric.value);
                result.add(metric.attributes.size());
                for (const auto &attribute : metric.attributes)
                {
                    result.add_text(attribute.key);
                    result.add_text(attribute.value);
                }
            }
            result.add(batch.logs.size());
            for (const auto &log : batch.logs)
            {
                result.add(log.timestamp);
                result.add(static_cast<std::uint64_t>(log.severity));
                result.add_text(log.message);
                result.add(log.attributes.size());
                for (const auto &attribute : log.attributes)
                {
                    result.add_text(attribute.key);
                    result.add_text(attribute.value);
                }
            }
        }
        return result;
    }

    // Read selected Protobuf fields and take the sum of their values without copying strings.
    template <bool Full>
    ReadResult read_batch(const telemetry::protobuf::TelemetryBatch &batch)
    {
        ReadResult result;
        result.add(batch.batch_id());
        if constexpr (!Full)
        {
            // Use zero as the default value when the batch has no first metric to read.
            result.add_metric(batch.metrics_size() == 0 ? 0.0 : batch.metrics(0).value());
        }
        else
        {
            result.add_text(batch.service_name());
            result.add(batch.timestamp());
            result.add(batch.metrics_size());
            for (const auto &metric : batch.metrics())
            {
                result.add_text(metric.name());
                result.add_metric(metric.value());
                result.add(metric.attributes_size());
                for (const auto &attribute : metric.attributes())
                {
                    result.add_text(attribute.key());
                    result.add_text(attribute.value());
                }
            }
            result.add(batch.logs_size());
            for (const auto &log : batch.logs())
            {
                result.add(log.timestamp());
                result.add(static_cast<std::uint64_t>(log.severity()));
                result.add_text(log.message());
                result.add(log.attributes_size());
                for (const auto &attribute : log.attributes())
                {
                    result.add_text(attribute.key());
                    result.add_text(attribute.value());
                }
            }
        }
        return result;
    }

    // Helper to view string bytes without copying and treat missing strings as empty.
    std::string_view text_view(const flatbuffers::String *text)
    {
        // Return an empty view if the string is missing.
        return text ? std::string_view(text->data(), text->size()) : std::string_view{};
    }

    // Read selected FlatBuffers fields and sum their values without copying strings.
    template <bool Full>
    ReadResult read_batch(const telemetry::flatbuffers::TelemetryBatch &batch)
    {
        ReadResult result;
        result.add(batch.batch_id());
        const auto *metrics = batch.metrics();
        if constexpr (!Full)
        {
            // Use zero if the metrics vector is missing or empty.
            result.add_metric(metrics && metrics->size() > 0 ? metrics->Get(0)->value() : 0.0);
        }
        else
        {
            result.add_text(text_view(batch.service_name()));
            result.add(batch.timestamp());
            result.add(metrics ? metrics->size() : 0);
            if (metrics)
            {
                for (const auto *metric : *metrics)
                {
                    result.add_text(text_view(metric->name()));
                    result.add_metric(metric->value());
                    const auto *attributes = metric->attributes();
                    result.add(attributes ? attributes->size() : 0);
                    if (attributes)
                    {
                        for (const auto *attribute : *attributes)
                        {
                            result.add_text(text_view(attribute->key()));
                            result.add_text(text_view(attribute->value()));
                        }
                    }
                }
            }
            const auto *logs = batch.logs();
            result.add(logs ? logs->size() : 0);
            if (logs)
            {
                for (const auto *log : *logs)
                {
                    result.add(log->timestamp());
                    result.add(static_cast<std::uint64_t>(log->severity()));
                    result.add_text(text_view(log->message()));
                    const auto *attributes = log->attributes();
                    result.add(attributes ? attributes->size() : 0);
                    if (attributes)
                    {
                        for (const auto *attribute : *attributes)
                        {
                            result.add_text(text_view(attribute->key()));
                            result.add_text(text_view(attribute->value()));
                        }
                    }
                }
            }
        }
        return result;
    }

    // Measure Protobuf read time including message parsing and cleanup.
    template <bool Full>
    void BM_ReadProtobuf(benchmark::State &state)
    {
        // Serialize the batch before timing and check that its read sums match the original.
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_protobuf(batch);
        telemetry::protobuf::TelemetryBatch prepared;
        if (!prepared.ParseFromString(encoded) ||
            read_batch<Full>(prepared) != read_batch<Full>(batch))
        {
            state.SkipWithError("Protobuf read does not match the original batch");
            return;
        }

        for (auto _ : state)
        {
            // Parse a fresh message each iteration before reading its fields.
            telemetry::protobuf::TelemetryBatch decoded;
            if (!decoded.ParseFromString(encoded))
            {
                state.SkipWithError("Failed to parse Protobuf batch");
                break;
            }
            auto result = read_batch<Full>(decoded);
            benchmark::DoNotOptimize(result);
        }

        // Report payload size and batch throughput after timing so reporting does not affect the measured time.
        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    // Measure FlatBuffers read time including root access but excluding verification.
    template <bool Full>
    void BM_ReadFlatBuffers(benchmark::State &state)
    {
        // Serialize the batch before timing and check that its read sums match the original.
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_flatbuffers(batch);
        auto *data = reinterpret_cast<const std::uint8_t *>(encoded.data());
        auto size = encoded.size();

        // Verify the FlatBuffers structure before timing to exclude validation cost from the measured read time.
        flatbuffers::Verifier verifier(data, size);
        if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier))
        {
            state.SkipWithError("Invalid FlatBuffers batch");
            return;
        }

        // Keep encoded alive while using this view into its buffer.
        auto *view = telemetry::flatbuffers::GetTelemetryBatch(data);
        if (read_batch<Full>(*view) != read_batch<Full>(batch))
        {
            state.SkipWithError("FlatBuffers read does not match the original batch");
            return;
        }

        // Measure root access and field reads on each iteration.
        for (auto _ : state)
        {
            benchmark::DoNotOptimize(data);
            auto *root = telemetry::flatbuffers::GetTelemetryBatch(data);
            auto result = read_batch<Full>(*root);
            benchmark::DoNotOptimize(result);
        }

        // Report payload size and batch throughput after timing so reporting does not affect the measured time.
        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    // Select partial or full reads with matching workloads across both formats.
    // Note: False selects partial reads and true selects full reads at compile time.
    BENCHMARK_TEMPLATE(BM_ReadProtobuf, false)
        ->Name("BM_ParseAndReadPartialProtobuf")
        ->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, false)
        ->Name("BM_ReadPartialFlatBuffers")
        ->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, true)
        ->Name("BM_ParseAndReadFullProtobuf")
        ->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, true)
        ->Name("BM_ReadFullFlatBuffers")
        ->Apply(workloads);

} // namespace