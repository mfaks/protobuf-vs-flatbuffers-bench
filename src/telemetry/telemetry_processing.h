#ifndef TELEMETRY_PROCESSING_H
#define TELEMETRY_PROCESSING_H

#include <cstdint>

namespace telemetry
{
    struct TelemetryBatch;
    namespace protobuf
    {
        class TelemetryBatch;
    }
    namespace flatbuffers
    {
        struct TelemetryBatch;
    }

    struct ReadResult
    {
        std::uint64_t integer_sum = 0;
        double metric_sum = 0.0;
        std::uint64_t string_byte_sum = 0;

        // Default equality over the three sums.
        // The tests compare results from the Protobuf and FlatBuffers forms against the original batch.
        bool operator==(const ReadResult&) const = default;
    };

    ReadResult process_batch(const TelemetryBatch& batch);
    ReadResult process_batch(const protobuf::TelemetryBatch& batch);
    ReadResult process_batch(const flatbuffers::TelemetryBatch& batch);
} // namespace telemetry

#endif
