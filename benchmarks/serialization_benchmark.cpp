#include "serialization/flatbuffers_serializer.h"
#include "serialization/protobuf_serializer.h"
#include "telemetry/telemetry_generator.h"
#include "workloads.h"

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>

namespace
{
    // The timed loop includes serialization, allocation, and cleanup.
    template <typename Encode> void BM_Encode(benchmark::State& state, Encode encode)
    {
        // Generate input before the benchmark loop to exclude generation time.
        const auto batch = telemetry::generate_batch(
            static_cast<std::size_t>(state.range(0)), static_cast<std::size_t>(state.range(1))
        );

        // The sample gives the payload size without an extra encode in the timed loop.
        const auto encoded_sample = encode(batch);

        for (auto _ : state)
        {
            auto encoded = encode(batch);

            // DoNotOptimize and ClobberMemory prevent dead-code removal of serialization.
            auto* data = encoded.data();
            auto size = encoded.size();
            benchmark::DoNotOptimize(data);
            benchmark::DoNotOptimize(size);
            benchmark::ClobberMemory();
        }

        // Report counters after the timed loop to exclude their cost from the measurement.
        state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());
        state.SetItemsProcessed(state.iterations());
        state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
    }

    // Each registration below binds one serializer to BM_Encode and gives the case a name.
    // The serializers have default arguments, so lambdas pass them as one-argument functions.
    BENCHMARK_CAPTURE(
        BM_Encode,
        Protobuf,
        [](const telemetry::TelemetryBatch& batch) { return telemetry::serialize_protobuf(batch); }
    )
        ->Name("BM_EncodeProtobuf")
        ->Apply(workloads);

    BENCHMARK_CAPTURE(
        BM_Encode,
        ProtobufArena,
        [](const telemetry::TelemetryBatch& batch) { return telemetry::serialize_protobuf(batch, true); }
    )
        ->Name("BM_EncodeProtobufArena")
        ->Apply(workloads);

    BENCHMARK_CAPTURE(
        BM_Encode,
        FlatBuffers,
        [](const telemetry::TelemetryBatch& batch) { return telemetry::serialize_flatbuffers(batch); }
    )
        ->Name("BM_EncodeFlatBuffers")
        ->Apply(workloads);

    // The builder starts at the final payload size, so the buffer never grows during the encode.
    void BM_EncodeFlatBuffersPresized(benchmark::State& state)
    {
        const auto final_size = telemetry::serialize_flatbuffers(telemetry::generate_batch(
                                                                     static_cast<std::size_t>(state.range(0)),
                                                                     static_cast<std::size_t>(state.range(1))
                                                                 ))
                                    .size();
        BM_Encode(
            state, [final_size](const telemetry::TelemetryBatch& batch)
            { return telemetry::serialize_flatbuffers(batch, final_size); }
        );
    }
    BENCHMARK(BM_EncodeFlatBuffersPresized)->Apply(workloads);
} // namespace
