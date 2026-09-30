#include "src/telemetry_generator.h"
#include "src/protobuf_serializer.h"
#include "telemetry.pb.h"

#include <iostream>
#include <cstddef>

int main() {
    
    // Generate a telemetry batch specifiying (metric count, log count).
    const auto batch = telemetry::generate_batch(1, 1);

    // Serialize the shared telemetry model into Protobuf binary bytes.
    const auto bytes = telemetry::serialize_protobuf(batch);

    // Parse the bytes into a generated Protobuf message as part of a smoke test.
    telemetry::protobuf::TelemetryBatch decoded;
    if (!decoded.ParseFromString(bytes)) {
        std::cerr << "Failed to parse batch\n";
        return 1;
    }

    // Verify batch metadata and record counts before indexing into the records.
    if (decoded.batch_id() != batch.batch_id ||
        decoded.service_name() != batch.service_name ||
        decoded.timestamp() != batch.timestamp ||
        static_cast<std::size_t>(decoded.metrics_size()) != batch.metrics.size() ||
        static_cast<std::size_t>(decoded.logs_size()) != batch.logs.size()) {
        std::cerr << "Decoded batch does not match the original\n";
        return 1;
    }

    // Check metric values and their nested attributes.
    for (std::size_t i = 0; i < batch.metrics.size(); i++) {
        const auto& original = batch.metrics[i];
        const auto& parsed = decoded.metrics(static_cast<int>(i));

        if (parsed.name() != original.name ||
            parsed.value() != original.value ||
            static_cast<std::size_t>(parsed.attributes_size()) != original.attributes.size()) {
            std::cerr << "Metric mismatch at index " << i << '\n';
            return 1;
        }

        for (std::size_t j = 0; j < original.attributes.size(); j++) {
            const auto& original_attribute = original.attributes[j];
            const auto& parsed_attribute = parsed.attributes(static_cast<int>(j));

            if (parsed_attribute.key() != original_attribute.key ||
                parsed_attribute.value() != original_attribute.value) {
                std::cerr << "Attribute mismatch in metric " << i
                          << " at index " << j << '\n';
                return 1;
            }
        }
    }

    // Check log values and their nested attributes.
    for (std::size_t i = 0; i < batch.logs.size(); i++) {
        const auto& original = batch.logs[i];
        const auto& parsed = decoded.logs(static_cast<int>(i));

        if (parsed.timestamp() != original.timestamp ||
            parsed.message() != original.message ||
            parsed.severity() != static_cast<telemetry::protobuf::Severity>(original.severity) ||
            static_cast<std::size_t>(parsed.attributes_size()) != original.attributes.size()) {
            std::cerr << "Log mismatch at index " << i << '\n';
            return 1;
        }

        for (std::size_t j = 0; j < original.attributes.size(); j++) {
            const auto& original_attribute = original.attributes[j];
            const auto& parsed_attribute = parsed.attributes(static_cast<int>(j));

            if (parsed_attribute.key() != original_attribute.key ||
                parsed_attribute.value() != original_attribute.value) {
                std::cerr << "Attribute mismatch in log " << i << " at index " << j << '\n';
                return 1;
            }
        }
    }

    // Print the payload size and decoded record counts.
    std::cout << "Serialized size: " << bytes.size() << " bytes\n";
    std::cout << "Metrics: " << decoded.metrics_size() << ", logs: " << decoded.logs_size() << '\n';

    return 0;
}