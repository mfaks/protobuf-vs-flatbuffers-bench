#include "telemetry_processing.h"
#include "telemetry.pb.h"
#include "telemetry/telemetry.h"
#include "telemetry_generated.h"

#include <string_view>

namespace
{
    // Fold one string into the checksum.
    // The length goes to integer_sum and each byte goes to string_byte_sum.
    void add_text(telemetry::ReadResult& result, std::string_view text)
    {
        result.integer_sum += text.size();

        for (unsigned char c : text)
        {
            result.string_byte_sum += c;
        }
    }
} // namespace

namespace telemetry
{
    // Walk every field of one batch and fold the values into a checksum.
    // The three overloads give the same totals for the same input.
    ReadResult process_batch(const TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum += batch.batch_id;
        add_text(result, batch.service_name);
        result.integer_sum += batch.timestamp;

        result.integer_sum += batch.metrics.size();
        for (const auto& metric : batch.metrics)
        {
            add_text(result, metric.name);
            result.metric_sum += metric.value;
            result.integer_sum += metric.attributes.size();

            for (const auto& attribute : metric.attributes)
            {
                add_text(result, attribute.key);
                add_text(result, attribute.value);
            }
        }

        result.integer_sum += batch.logs.size();
        for (const auto& log : batch.logs)
        {
            result.integer_sum += log.timestamp;
            result.integer_sum += static_cast<std::uint64_t>(log.severity);
            add_text(result, log.message);
            result.integer_sum += log.attributes.size();

            for (const auto& attribute : log.attributes)
            {
                add_text(result, attribute.key);
                add_text(result, attribute.value);
            }
        }

        return result;
    }

    ReadResult process_batch(const protobuf::TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum += batch.batch_id();
        add_text(result, batch.service_name());
        result.integer_sum += batch.timestamp();

        result.integer_sum += batch.metrics_size();
        for (const auto& metric : batch.metrics())
        {
            add_text(result, metric.name());
            result.metric_sum += metric.value();
            result.integer_sum += metric.attributes_size();

            for (const auto& attribute : metric.attributes())
            {
                add_text(result, attribute.key());
                add_text(result, attribute.value());
            }
        }

        result.integer_sum += batch.logs_size();
        for (const auto& log : batch.logs())
        {
            result.integer_sum += log.timestamp();
            result.integer_sum += static_cast<std::uint64_t>(log.severity());
            add_text(result, log.message());
            result.integer_sum += log.attributes_size();

            for (const auto& attribute : log.attributes())
            {
                add_text(result, attribute.key());
                add_text(result, attribute.value());
            }
        }

        return result;
    }

    // FlatBuffers returns null for a missing list.
    // Treat a null list the same as an empty list. Both add zero to the counts.
    ReadResult process_batch(const flatbuffers::TelemetryBatch& batch)
    {
        ReadResult result;
        result.integer_sum += batch.batch_id();
        add_text(result, ::flatbuffers::GetStringView(batch.service_name()));
        result.integer_sum += batch.timestamp();

        if (const auto* metrics = batch.metrics())
        {
            result.integer_sum += metrics->size();
            for (const auto* metric : *metrics)
            {
                add_text(result, ::flatbuffers::GetStringView(metric->name()));
                result.metric_sum += metric->value();

                if (const auto* attributes = metric->attributes())
                {
                    result.integer_sum += attributes->size();
                    for (const auto* attribute : *attributes)
                    {
                        add_text(result, ::flatbuffers::GetStringView(attribute->key()));
                        add_text(result, ::flatbuffers::GetStringView(attribute->value()));
                    }
                }
            }
        }

        if (const auto* logs = batch.logs())
        {
            result.integer_sum += logs->size();
            for (const auto* log : *logs)
            {
                result.integer_sum += log->timestamp();
                result.integer_sum += static_cast<std::uint64_t>(log->severity());
                add_text(result, ::flatbuffers::GetStringView(log->message()));

                if (const auto* attributes = log->attributes())
                {
                    result.integer_sum += attributes->size();
                    for (const auto* attribute : *attributes)
                    {
                        add_text(result, ::flatbuffers::GetStringView(attribute->key()));
                        add_text(result, ::flatbuffers::GetStringView(attribute->value()));
                    }
                }
            }
        }

        return result;
    }
} // namespace telemetry
