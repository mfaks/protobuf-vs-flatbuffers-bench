#include "workloads.h"
#include "telemetry/telemetry_generator.h"
#include "telemetry/telemetry_processing.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"
#include "telemetry.pb.h"
#include "telemetry_generated.h"

#include <benchmark/benchmark.h>

#include <cstdint>

namespace
{
    using telemetry::ReadResult;

    // Partial reads take only the batch ID and the first metric value (zero if there are no metrics).
    ReadResult read_partial(const telemetry::TelemetryBatch &batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id;
        result.metric_sum = batch.metrics.empty() ? 0.0 : batch.metrics.front().value;
        return result;
    }

    ReadResult read_partial(const telemetry::protobuf::TelemetryBatch &batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id();
        result.metric_sum = batch.metrics_size() == 0 ? 0.0 : batch.metrics(0).value();
        return result;
    }

    ReadResult read_partial(const telemetry::flatbuffers::TelemetryBatch &batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id();
        const auto *metrics = batch.metrics();
        result.metric_sum = metrics && metrics->size() > 0 ? metrics->Get(0)->value() : 0.0;
        return result;
    }

    // Full reads use process_batch, which reads every field without copying strings.
    template <bool Full, typename Batch>
    ReadResult read_batch(const Batch &batch)
    {
        if constexpr (Full)
        {
            return telemetry::process_batch(batch);
        }
        else
        {
            return read_partial(batch);
        }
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