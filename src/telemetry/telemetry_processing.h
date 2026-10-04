#ifndef TELEMETRY_PROCESSING_H
#define TELEMETRY_PROCESSING_H

#include <cstdint>

namespace telemetry
{
    // Declare the batch types here so this header doesn't need the large generated headers.
    struct TelemetryBatch;
    namespace protobuf { class TelemetryBatch; }     // Protobuf generates a class.
    namespace flatbuffers { struct TelemetryBatch; } // FlatBuffers generates a struct.

    // Totals of every field read. Matching totals suggest, but don't prove, that two batches are the same.
    struct ReadResult
    {
        std::uint64_t integer_sum = 0;
        double metric_sum = 0.0;
        std::uint64_t string_byte_sum = 0;

        bool operator==(const ReadResult &) const = default;
    };

    // Read every field of a batch and return the totals.
    ReadResult process_batch(const TelemetryBatch &batch);
    ReadResult process_batch(const protobuf::TelemetryBatch &batch);
    ReadResult process_batch(const flatbuffers::TelemetryBatch &batch);
}

#endif // TELEMETRY_PROCESSING_H
