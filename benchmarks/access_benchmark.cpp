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

    template <bool Full, bool UseArena = false> void BM_ReadProtobuf(benchmark::State& state)
    {
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_protobuf(batch);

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

        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    template <bool Full, bool Verify = false> void BM_ReadFlatBuffers(benchmark::State& state)
    {
        const auto batch = telemetry::generate_batch(state.range(0), state.range(1));
        const auto encoded = telemetry::serialize_flatbuffers(batch);
        auto* data = reinterpret_cast<const std::uint8_t*>(encoded.data());
        auto size = encoded.size();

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

        state.counters["payload_bytes"] = static_cast<double>(encoded.size());
        state.SetItemsProcessed(state.iterations());
    }

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, false)->Name("BM_ParseAndReadPartialProtobuf")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, false, true)->Name("BM_ParseAndReadPartialProtobufArena")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, false)->Name("BM_ReadPartialFlatBuffers")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, true)->Name("BM_ParseAndReadFullProtobuf")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadProtobuf, true, true)->Name("BM_ParseAndReadFullProtobufArena")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, true)->Name("BM_ReadFullFlatBuffers")->Apply(workloads);

    BENCHMARK_TEMPLATE(BM_ReadFlatBuffers, true, true)->Name("BM_VerifyAndReadFullFlatBuffers")->Apply(workloads);
} // namespace
