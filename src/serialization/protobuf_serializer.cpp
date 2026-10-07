#include "protobuf_serializer.h"
#include "telemetry.pb.h"

#include <stdexcept>

namespace telemetry
{
    // Copy one batch into a Protobuf message and encode it.
    // Proto3 omits a field that equals its default value, so the output can be smaller than the input.
    std::string serialize_protobuf(const TelemetryBatch& batch)
    {
        protobuf::TelemetryBatch message;
        message.set_batch_id(batch.batch_id);
        message.set_service_name(batch.service_name);
        message.set_timestamp(batch.timestamp);

        for (const auto& metric : batch.metrics)
        {
            auto* proto_metric = message.add_metrics();
            proto_metric->set_name(metric.name);
            proto_metric->set_value(metric.value);

            for (const auto& attribute : metric.attributes)
            {
                auto* proto_attribute = proto_metric->add_attributes();
                proto_attribute->set_key(attribute.key);
                proto_attribute->set_value(attribute.value);
            }
        }

        for (const auto& log : batch.logs)
        {
            auto* proto_log = message.add_logs();
            proto_log->set_timestamp(log.timestamp);
            proto_log->set_message(log.message);
            // The domain enum and the Protobuf enum share the same numeric values, so the cast is safe.
            proto_log->set_severity(static_cast<protobuf::Severity>(log.severity));

            for (const auto& attribute : log.attributes)
            {
                auto* proto_attribute = proto_log->add_attributes();
                proto_attribute->set_key(attribute.key);
                proto_attribute->set_value(attribute.value);
            }
        }

        std::string output;
        if (!message.SerializeToString(&output))
        {
            throw std::runtime_error("Failed to serialize telemetry batch");
        }
        return output;
    }
} // namespace telemetry
