#include "telemetry/telemetry_generator.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"

#include <benchmark/benchmark.h>
#include <cstddef>
#include <cstdint>

static void BM_EncodeProtobuf(benchmark::State& state)
{
    // Generate batch input outside the benchmark loop to exclude telemetry generation time from results.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize one sample outside the benchmark loop to get its byte size without timing extra serialization.
    const auto encoded_sample = telemetry::serialize_protobuf(batch);

    // Encode one batch per iteration to measure serialization time, including memory allocation and cleanup.
    for (auto _ : state)
    {
        auto encoded = telemetry::serialize_protobuf(batch);

        // Pass the output pointer and size through optimization barriers to prevent the compiler from removing serialization work that could influence results.
        auto* data = encoded.data();
        auto size = encoded.size();
        benchmark::DoNotOptimize(data);
        benchmark::DoNotOptimize(size);
        benchmark::ClobberMemory();
    }

    // Report the sample size after the benchmark loop to determine how many serialized bytes each batch produces.
    state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

    // Count one batch per iteration to determine encoding throughput in batches per second.
    state.SetItemsProcessed(state.iterations());

    // Count serialized bytes across all iterations to determine bytes produced per second.
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
}

static void BM_EncodeFlatbuffer(benchmark::State& state)
{
    // Generate batch input outside the benchmark loop to exclude telemetry generation time from results.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize one sample outside the benchmark loop to get its byte size without timing extra serialization.
    const auto encoded_sample = telemetry::serialize_flatbuffers(batch);

    // Encode one batch per iteration to measure buffer construction, copying into the output string, and cleanup.
    for (auto _ : state)
    {
        auto encoded = telemetry::serialize_flatbuffers(batch);

        // Pass the output pointer and size through optimization barriers to prevent the compiler from removing serialization work that could influence results.
        auto* data = encoded.data();
        auto size = encoded.size();
        benchmark::DoNotOptimize(data);
        benchmark::DoNotOptimize(size);
        benchmark::ClobberMemory();
    }

    // Report the sample size after the benchmark loop to determine how many serialized bytes each batch produces.
    state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

    // Count one batch per iteration to determine encoding throughput in batches per second.
    state.SetItemsProcessed(state.iterations());

    // Count serialized bytes across all iterations to determine bytes produced per second.
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
}

// Register four workloads for comparision (sizes: tiny, small, medium, large).
// Arguments: {metric count, log count}.
BENCHMARK(BM_EncodeProtobuf)
    ->Args({1, 0})
    ->Args({10, 10})
    ->Args({100, 500})
    ->Args({1000, 5000});

BENCHMARK(BM_EncodeFlatbuffer)
    ->Args({1, 0})
    ->Args({10, 10})
    ->Args({100, 500})
    ->Args({1000, 5000});