#include "workloads.h"
#include "telemetry/telemetry_generator.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"

#include <benchmark/benchmark.h>
#include <cstddef>
#include <cstdint>

namespace
{
    // Measure Protobuf encoding time including memory allocation and cleanup.
    void BM_EncodeProtobuf(benchmark::State &state)
    {
        // Generate input before the benchmark loop to exclude generation time.
        const auto batch = telemetry::generate_batch(
            static_cast<std::size_t>(state.range(0)), // Metric count.
            static_cast<std::size_t>(state.range(1))  // Log count.
        );

        // Serialize a sample before timing to determine the payload size.
        const auto encoded_sample = telemetry::serialize_protobuf(batch);

        // Encode one batch per iteration including memory allocation and cleanup.
        for (auto _ : state)
        {
            auto encoded = telemetry::serialize_protobuf(batch);

            // Keep output visible to the compiler to help preserve encoding work.
            auto *data = encoded.data();
            auto size = encoded.size();
            benchmark::DoNotOptimize(data);
            benchmark::DoNotOptimize(size);
            benchmark::ClobberMemory();
        }

        // Report serialized bytes per batch after timing to exclude reporting work.
        state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

        // Count completed batches so Google Benchmark reports batches per second.
        state.SetItemsProcessed(state.iterations());

        // Count output bytes so Google Benchmark reports bytes produced per second.
        state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
    }

    // Measure FlatBuffers encoding time including the output copy and cleanup.
    void BM_EncodeFlatBuffers(benchmark::State &state)
    {
        // Generate input before the benchmark loop to exclude generation time.
        const auto batch = telemetry::generate_batch(
            static_cast<std::size_t>(state.range(0)), // Metric count.
            static_cast<std::size_t>(state.range(1))  // Log count.
        );

        // Serialize a sample before timing to determine the payload size.
        const auto encoded_sample = telemetry::serialize_flatbuffers(batch);

        // Encode one batch per iteration including the output string copy and cleanup.
        for (auto _ : state)
        {
            auto encoded = telemetry::serialize_flatbuffers(batch);

            // Keep output visible to the compiler to help preserve encoding work.
            auto *data = encoded.data();
            auto size = encoded.size();
            benchmark::DoNotOptimize(data);
            benchmark::DoNotOptimize(size);
            benchmark::ClobberMemory();
        }

        // Report serialized bytes per batch after timing to exclude reporting work.
        state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

        // Count completed batches so Google Benchmark reports batches per second.
        state.SetItemsProcessed(state.iterations());

        // Count output bytes so Google Benchmark reports bytes produced per second.
        state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
    }

    BENCHMARK(BM_EncodeProtobuf)
        ->Apply(workloads);

    BENCHMARK(BM_EncodeFlatBuffers)
        ->Apply(workloads);
} // namespace