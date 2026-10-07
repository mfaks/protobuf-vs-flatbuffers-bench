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
    BENCHMARK_CAPTURE(BM_Encode, Protobuf, telemetry::serialize_protobuf)->Name("BM_EncodeProtobuf")->Apply(workloads);

    BENCHMARK_CAPTURE(BM_Encode, FlatBuffers, telemetry::serialize_flatbuffers)
        ->Name("BM_EncodeFlatBuffers")
        ->Apply(workloads);
} // namespace
