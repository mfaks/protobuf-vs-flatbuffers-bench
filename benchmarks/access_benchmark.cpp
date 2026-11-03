#include "serialization/flatbuffers_serializer.h"
#include "serialization/protobuf_serializer.h"
#include "telemetry.pb.h"
#include "telemetry/telemetry_generator.h"
#include "telemetry/telemetry_processing.h"
#include "telemetry_generated.h"
#include "workloads.h"

#include <benchmark/benchmark.h>
#include <google/protobuf/arena.h>

#include <cstdint>

namespace
{
    using telemetry::ReadResult;

    // These overloads read the batch id and the first metric value only.
    // A partial read measures a small part of a batch.
    ReadResult read_partial(const telemetry::TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id;
        result.metric_sum = batch.metrics.empty() ? 0.0 : batch.metrics.front().value;
        return result;
    }

    ReadResult read_partial(const telemetry::protobuf::TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id();
        result.metric_sum = batch.metrics_size() == 0 ? 0.0 : batch.metrics(0).value();
        return result;
    }

    ReadResult read_partial(const telemetry::flatbuffers::TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum = batch.batch_id();
        const auto* metrics = batch.metrics();
        result.metric_sum = metrics && metrics->size() > 0 ? metrics->Get(0)->value() : 0.0;
        return result;
    }

    // This template selects the read function at compile time.
    // The full read processes all fields of the batch.
    template <bool Full, typename Batch> ReadResult read_batch(const Batch& batch)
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

    // This benchmark measures a Protobuf read. The measurement includes message parse and cleanup.
    // UseArena=true allocates the message and its strings in an arena that is freed in one step.
    template <bool Full, bool UseArena = false> void BM_ReadProtobuf(benchmark::State& state)
    {
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_protobuf(batch);

        // Each call includes allocation, parsing, and cleanup of a new message.
        const auto parse_and_read = [&encoded](ReadResult& result)
        {
            if constexpr (UseArena)
            {
                google::protobuf::Arena arena;
                auto* decoded = google::protobuf::Arena::Create<telemetry::protobuf::TelemetryBatch>(&arena);
                if (!decoded->ParseFromString(encoded))
                {
                    return false;
                }
                result = read_batch<Full>(*decoded);
            }
            else
            {
                telemetry::protobuf::TelemetryBatch decoded;
                if (!decoded.ParseFromString(encoded))
                {
                    return false;
                }
                result = read_batch<Full>(decoded);
            }
            return true;
        };

        // Validate with the same code path. The validation message is freed before the timed loop.
        ReadResult expected;
        if (!parse_and_read(expected) || expected != read_batch<Full>(batch))
        {
            state.SkipWithError("Protobuf read does not match the original batch");
            return;
        }

        for (auto _ : state)
        {
            ReadResult result;
            if (!parse_and_read(result))
            {
                state.SkipWithError("Failed to parse Protobuf batch");
                break;
            }
            benchmark::DoNotOptimize(result);
        }

        // Report counters after the timed loop to exclude their cost from the measurement.
        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    // This benchmark measures a FlatBuffers read.
    // The read has no parse step and no copy.
    // Verify=true verifies the buffer in each iteration like a server does for untrusted input.
    template <bool Full, bool Verify = false> void BM_ReadFlatBuffers(benchmark::State& state)
    {
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_flatbuffers(batch);
        auto* data = reinterpret_cast<const std::uint8_t*>(encoded.data());
        auto size = encoded.size();

        // Validate the FlatBuffers structure before the timed loop to exclude validation cost.
        flatbuffers::Verifier verifier(data, size);
        if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier))
        {
            state.SkipWithError("Invalid FlatBuffers batch");
            return;
        }

        // FlatBuffers Get returns a view into the buffer bytes.
        // The encoded string must live as long as the view is used.
        auto* view = telemetry::flatbuffers::GetTelemetryBatch(data);
        if (read_batch<Full>(*view) != read_batch<Full>(batch))
        {
            state.SkipWithError("FlatBuffers read does not match the original batch");
            return;
        }

        // This loop measures each read in place from the root.
        // The DoNotOptimize calls make sure that the compiler keeps the reads.
        for (auto _ : state)
        {
            benchmark::DoNotOptimize(data);
            if constexpr (Verify)
            {
                flatbuffers::Verifier timed_verifier(data, size);
                if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(timed_verifier))
                {
                    state.SkipWithError("Invalid FlatBuffers batch");
                    break;
                }
            }
            auto* root = telemetry::flatbuffers::GetTelemetryBatch(data);
            auto result = read_batch<Full>(*root);
            benchmark::DoNotOptimize(result);
        }

        // Report counters after the timed loop to exclude their cost from the measurement.
        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    // The template argument Full selects the read mode for the benchmarks below.
    // Full=false selects a partial read. Full=true selects a full read.
    BENCHMARK_TEMPLATE(BM_ReadProtobuf, false)->Name("BM_ParseAndReadPartialProtobuf")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, false, true)->Name("BM_ParseAndReadPartialProtobufArena")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, false)->Name("BM_ReadPartialFlatBuffers")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, true)->Name("BM_ParseAndReadFullProtobuf")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, true, true)->Name("BM_ParseAndReadFullProtobufArena")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, true)->Name("BM_ReadFullFlatBuffers")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, true, true)->Name("BM_VerifyAndReadFullFlatBuffers")->Apply(workloads);
} // namespace
