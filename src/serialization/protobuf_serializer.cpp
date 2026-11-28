#include "protobuf_serializer.h"
#include "telemetry.pb.h"

#include <google/protobuf/arena.h>

#include <stdexcept>

namespace telemetry
{
    static_assert(
        static_cast<int>(Severity::SEVERITY_UNSPECIFIED) == protobuf::SEVERITY_UNSPECIFIED &&
        static_cast<int>(Severity::SEVERITY_DEBUG) == protobuf::SEVERITY_DEBUG &&
        static_cast<int>(Severity::SEVERITY_INFO) == protobuf::SEVERITY_INFO &&
        static_cast<int>(Severity::SEVERITY_WARN) == protobuf::SEVERITY_WARN &&
        static_cast<int>(Severity::SEVERITY_ERROR) == protobuf::SEVERITY_ERROR &&
        protobuf::Severity_MAX == protobuf::SEVERITY_ERROR
    );

    namespace
    {
        std::string fill_and_serialize(protobuf::TelemetryBatch& message, const TelemetryBatch& batch)
        {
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
    } // namespace

    std::string serialize_protobuf(const TelemetryBatch& batch, bool use_arena)
    {
        if (use_arena)
        {
            google::protobuf::Arena arena;
            return fill_and_serialize(*google::protobuf::Arena::Create<protobuf::TelemetryBatch>(&arena), batch);
        }
        protobuf::TelemetryBatch message;
        return fill_and_serialize(message, batch);
    }
} // namespace telemetry
