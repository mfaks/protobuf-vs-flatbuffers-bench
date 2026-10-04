#include "telemetry_processing.h"
#include "telemetry/telemetry.h"
#include "telemetry.pb.h"
#include "telemetry_generated.h"

#include <string_view>

// Kept outside namespace telemetry so flatbuffers:: means the library, not telemetry::flatbuffers.
namespace
{
    void add_integer(telemetry::ReadResult &result, std::uint64_t value)
    {
        result.integer_sum += value;
    }

    void add_metric(telemetry::ReadResult &result, double value)
    {
        result.metric_sum += value;
    }

    // Count the length as an integer, then add up every byte.
    void add_text(telemetry::ReadResult &result, std::string_view text)
    {
        add_integer(result, text.size());

        for (unsigned char c : text)
        {
            result.string_byte_sum += c;
        }
    }

    // View string bytes without copying. A missing string is treated as empty.
    std::string_view text_view(const flatbuffers::String *text)
    {
        return text ? std::string_view(text->data(), text->size()) : std::string_view{};
    }
}

namespace telemetry
{
    ReadResult process_batch(const TelemetryBatch &batch)
    {
        ReadResult result;
        add_integer(result, batch.batch_id);
        add_text(result, batch.service_name);
        add_integer(result, batch.timestamp);

        add_integer(result, batch.metrics.size());
        for (const auto &metric : batch.metrics)
        {
            add_text(result, metric.name);
            add_metric(result, metric.value);
            add_integer(result, metric.attributes.size());

            for (const auto &attribute : metric.attributes)
            {
                add_text(result, attribute.key);
                add_text(result, attribute.value);
            }
        }

        add_integer(result, batch.logs.size());
        for (const auto &log : batch.logs)
        {
            add_integer(result, log.timestamp);
            add_integer(result, static_cast<std::uint64_t>(log.severity));
            add_text(result, log.message);
            add_integer(result, log.attributes.size());

            for (const auto &attribute : log.attributes)
            {
                add_text(result, attribute.key);
                add_text(result, attribute.value);
            }
        }

        return result;
    }

    ReadResult process_batch(const protobuf::TelemetryBatch &batch)
    {
        ReadResult result;
        add_integer(result, batch.batch_id());
        add_text(result, batch.service_name());
        add_integer(result, batch.timestamp());

        add_integer(result, batch.metrics_size());
        for (const auto &metric : batch.metrics())
        {
            add_text(result, metric.name());
            add_metric(result, metric.value());
            add_integer(result, metric.attributes_size());

            for (const auto &attribute : metric.attributes())
            {
                add_text(result, attribute.key());
                add_text(result, attribute.value());
            }
        }

        add_integer(result, batch.logs_size());
        for (const auto &log : batch.logs())
        {
            add_integer(result, log.timestamp());
            add_integer(result, static_cast<std::uint64_t>(log.severity()));
            add_text(result, log.message());
            add_integer(result, log.attributes_size());

            for (const auto &attribute : log.attributes())
            {
                add_text(result, attribute.key());
                add_text(result, attribute.value());
            }
        }

        return result;
    }

    // FlatBuffers returns null for a missing list. A missing list adds nothing, the same as an empty one.
    ReadResult process_batch(const flatbuffers::TelemetryBatch &batch)
    {
        ReadResult result;
        add_integer(result, batch.batch_id());
        add_text(result, text_view(batch.service_name()));
        add_integer(result, batch.timestamp());

        if (const auto *metrics = batch.metrics())
        {
            add_integer(result, metrics->size());
            for (const auto *metric : *metrics)
            {
                add_text(result, text_view(metric->name()));
                add_metric(result, metric->value());

                if (const auto *attributes = metric->attributes())
                {
                    add_integer(result, attributes->size());
                    for (const auto *attribute : *attributes)
                    {
                        add_text(result, text_view(attribute->key()));
                        add_text(result, text_view(attribute->value()));
                    }
                }
            }
        }

        if (const auto *logs = batch.logs())
        {
            add_integer(result, logs->size());
            for (const auto *log : *logs)
            {
                add_integer(result, log->timestamp());
                add_integer(result, static_cast<std::uint64_t>(log->severity()));
                add_text(result, text_view(log->message()));

                if (const auto *attributes = log->attributes())
                {
                    add_integer(result, attributes->size());
                    for (const auto *attribute : *attributes)
                    {
                        add_text(result, text_view(attribute->key()));
                        add_text(result, text_view(attribute->value()));
                    }
                }
            }
        }

        return result;
    }
}
