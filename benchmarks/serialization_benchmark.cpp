#include "telemetry/telemetry_generator.h"
#include "serialization/protobuf_serializer.h"
#include "serialization/flatbuffers_serializer.h"
#include "telemetry.pb.h"
#include "telemetry_generated.h"

#include <benchmark/benchmark.h>
#include <flatbuffers/verifier.h>
#include <cstddef>
#include <cstdint>

// Measure the time to encode one batch as Protobuf including allocation and cleanup.
static void BM_EncodeProtobuf(benchmark::State& state)
{
    // Generate the input before the benchmark loop to exclude telemetry generation time.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize a sample before the benchmark loop to get its byte size without measuring this work.
    const auto encoded_sample = telemetry::serialize_protobuf(batch);

    // Encode one batch per iteration including memory allocation and cleanup.
    for (auto _ : state)
    {
        auto encoded = telemetry::serialize_protobuf(batch);

        // Keep the output visible to the compiler to help prevent removal of serialization work.
        auto* data = encoded.data();
        auto size = encoded.size();
        benchmark::DoNotOptimize(data);
        benchmark::DoNotOptimize(size);
        benchmark::ClobberMemory();
    }

    // Report the serialized bytes per batch after the benchmark loop to exclude reporting time.
    state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

    // Count one batch per iteration so Google Benchmark calculates batches per second.
    state.SetItemsProcessed(state.iterations());

    // Count bytes across all iterations so Google Benchmark calculates bytes produced per second.
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
}

// Measure the time to encode one batch as FlatBuffers including copying the output and cleanup.
static void BM_EncodeFlatbuffer(benchmark::State& state)
{
    // Generate the input before the benchmark loop to exclude telemetry generation time.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize a sample before the benchmark loop to get its byte size without measuring this work.
    const auto encoded_sample = telemetry::serialize_flatbuffers(batch);

    // Encode one batch per iteration including the output string copy and cleanup.
    for (auto _ : state)
    {
        auto encoded = telemetry::serialize_flatbuffers(batch);

        // Keep the output visible to the compiler to help prevent removal of serialization work.
        auto* data = encoded.data();
        auto size = encoded.size();
        benchmark::DoNotOptimize(data);
        benchmark::DoNotOptimize(size);
        benchmark::ClobberMemory();
    }

    // Report the serialized bytes per batch after the benchmark loop to exclude reporting time.
    state.counters["payload_bytes"] = static_cast<double>(encoded_sample.size());

    // Count one batch per iteration so Google Benchmark calculates batches per second.
    state.SetItemsProcessed(state.iterations());

    // Count bytes across all iterations so Google Benchmark calculates bytes produced per second.
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded_sample.size()));
}

// Measure the time to parse a Protobuf batch including allocation and cleanup.
static void BM_ParseProtobuf(benchmark::State& state)
{
    // Generate the input before the benchmark loop to exclude telemetry generation time.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize the input before the benchmark loop to exclude encoding time.
    const auto encoded = telemetry::serialize_protobuf(batch);

    for (auto _ : state)
    {
        // Create a fresh message to avoid reusing allocations between iterations.
        telemetry::protobuf::TelemetryBatch decoded;
        auto parsed = decoded.ParseFromString(encoded);

        // Stop the benchmark if parsing fails so failed work is not reported as success.
        if (!parsed)
        {
            state.SkipWithError("Failed to parse Protobuf batch");
            break;
        }

        // Keep the parsed message visible to the compiler to help preserve parsing work.
        benchmark::DoNotOptimize(decoded);
        benchmark::ClobberMemory();
    }

    // Report the serialized bytes per batch after the benchmark loop to exclude reporting time.
    state.counters["payload_bytes"] = static_cast<double>(encoded.size());

    // Count one parsed batch per iteration so Google Benchmark calculates batches per second.
    state.SetItemsProcessed(state.iterations());

    // Count input bytes across all iterations so Google Benchmark calculates bytes parsed per second.
    state.SetBytesProcessed(state.iterations() * static_cast<std::int64_t>(encoded.size()));
}

// Measure the time to obtain the root view of a FlatBuffers batch.
static void BM_GetRootFlatBuffers(benchmark::State& state)
{
    // Generate the input before the benchmark loop to exclude telemetry generation time.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize the input before the benchmark loop to exclude encoding time.
    const auto encoded = telemetry::serialize_flatbuffers(batch);

    // Verify the buffer before the benchmark loop to exclude verification time.
    flatbuffers::Verifier verifier(
        reinterpret_cast<const std::uint8_t*>(encoded.data()),
        encoded.size());

    // Stop the benchmark if the buffer is unsafe to access.
    if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier))
    {
        state.SkipWithError("Invalid FlatBuffers batch");
        return;
    }

    auto* data = encoded.data();
    for (auto _ : state)
    {
        // Make the input pointer opaque to discourage reuse of an earlier lookup.
        benchmark::DoNotOptimize(data);

        // Obtain a view into the buffer without copying the batch.
        auto* root = telemetry::flatbuffers::GetTelemetryBatch(data);

        // Keep the returned view visible to the compiler.
        benchmark::DoNotOptimize(root);
    }

    // Report the buffer size to identify the payload used for root access.
    state.counters["payload_bytes"] = static_cast<double>(encoded.size());

    // Count one lookup per iteration so Google Benchmark calculates lookups per second.
    state.SetItemsProcessed(state.iterations());
}

// Measure the time to check that a FlatBuffers batch has a valid buffer structure.
static void BM_VerifyFlatBuffers(benchmark::State& state)
{
    // Generate the input before the benchmark loop to exclude telemetry generation time.
    const auto batch = telemetry::generate_batch(
        static_cast<std::size_t>(state.range(0)), // Metric count.
        static_cast<std::size_t>(state.range(1))  // Log count.
    );

    // Serialize the input before the benchmark loop to exclude encoding time.
    const auto encoded = telemetry::serialize_flatbuffers(batch);

    auto* data = reinterpret_cast<const std::uint8_t*>(encoded.data());
    auto size = encoded.size();

    for (auto _ : state)
    {
        // Make the input opaque to discourage reuse of an earlier verification result.
        benchmark::DoNotOptimize(data);
        benchmark::DoNotOptimize(size);

        // Create a fresh verifier so each iteration starts with new verification state.
        flatbuffers::Verifier verifier(data, size);
        auto valid = telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier);

        // Keep the verification result visible to the compiler.
        benchmark::DoNotOptimize(valid);

        // Stop the benchmark if the buffer fails verification.
        if (!valid)
        {
            state.SkipWithError("Invalid FlatBuffers batch");
            break;
        }
    }

    // Report the serialized size of the buffer being verified.
    state.counters["payload_bytes"] = static_cast<double>(encoded.size());

    // Count one verification per iteration to report verifications per second.
    state.SetItemsProcessed(state.iterations());
}

// Register the same four workload sizes for each benchmark to compare equivalent inputs.
// Pass the metric count as the first argument and the log count as the second.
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

BENCHMARK(BM_ParseProtobuf)
    ->Args({1, 0})
    ->Args({10, 10})
    ->Args({100, 500})
    ->Args({1000, 5000});

BENCHMARK(BM_GetRootFlatBuffers)
    ->Args({1, 0})
    ->Args({10, 10})
    ->Args({100, 500})
    ->Args({1000, 5000});

BENCHMARK(BM_VerifyFlatBuffers)
    ->Args({1, 0})
    ->Args({10, 10})
    ->Args({100, 500})
    ->Args({1000, 5000});