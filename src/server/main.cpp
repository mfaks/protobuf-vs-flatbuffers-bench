#include "telemetry.pb.h"
#include "telemetry/telemetry_processing.h"
#include "telemetry_generated.h"

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <prometheus/counter.h>
#include <prometheus/histogram.h>
#include <prometheus/registry.h>
#include <prometheus/text_serializer.h>

#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>

namespace
{
    double seconds_since(const std::chrono::steady_clock::time_point& start)
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }

    void send_json(httplib::Response& res, int status, const nlohmann::json& body)
    {
        res.status = status;
        res.set_content(body.dump(), "application/json");
    }

    // Send the processing totals as JSON. The client checks these three field names.
    void send_summary(httplib::Response& res, const telemetry::ReadResult& result)
    {
        send_json(
            res, 200,
            {{"integer_sum", result.integer_sum},
             {"metric_sum", result.metric_sum},
             {"string_byte_sum", result.string_byte_sum}}
        );
    }

    void send_invalid_batch(httplib::Response& res, const char* message)
    {
        send_json(res, 400, {{"error", message}});
    }

    // This struct holds the metrics for one format. Each endpoint uses its own set.
    struct IngestMetrics
    {
        prometheus::Counter& requests;
        prometheus::Counter& processed;
        prometheus::Counter& decode_failures;
        prometheus::Histogram& decode_seconds;
        prometheus::Histogram& processing_seconds;
        prometheus::Histogram& payload_bytes;
    };

    // Create the metric set for one format and attach a format label to each metric.
    IngestMetrics register_format(prometheus::Registry& registry, const char* format)
    {
        const prometheus::Labels label{{"format", format}};

        // The time buckets span one microsecond to 100 milliseconds.
        static const prometheus::Histogram::BucketBoundaries time_buckets = {0.000001, 0.000002, 0.000005, 0.00001,
                                                                             0.00002,  0.00005,  0.0001,   0.0002,
                                                                             0.0005,   0.001,    0.002,    0.005,
                                                                             0.01,     0.02,     0.05,     0.1};
        // The payload buckets span 16 bytes to 1 MiB.
        static const prometheus::Histogram::BucketBoundaries payload_buckets = {
            16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536, 131072, 262144, 524288, 1048576
        };

        return IngestMetrics{
            prometheus::BuildCounter()
                .Name("telemetry_requests_total")
                .Help("Ingestion requests received")
                .Register(registry)
                .Add(label),
            prometheus::BuildCounter()
                .Name("telemetry_processed_total")
                .Help("Requests processed successfully")
                .Register(registry)
                .Add(label),
            prometheus::BuildCounter()
                .Name("telemetry_decode_failures_total")
                .Help("Requests rejected because the body failed validation")
                .Register(registry)
                .Add(label),
            prometheus::BuildHistogram()
                .Name("telemetry_decode_seconds")
                .Help("Validation time: Protobuf parsing or FlatBuffers "
                      "verification")
                .Register(registry)
                .Add(label, time_buckets),
            prometheus::BuildHistogram()
                .Name("telemetry_processing_seconds")
                .Help("Field-by-field processing time after validation")
                .Register(registry)
                .Add(label, time_buckets),
            prometheus::BuildHistogram()
                .Name("telemetry_payload_bytes")
                .Help("Request body size")
                .Register(registry)
                .Add(label, payload_buckets),
        };
    }
} // namespace

int main(int argc, char** argv)
{
    int port = 8080;
    std::string bind_address = "127.0.0.1";
    if (argc > 3)
    {
        std::cerr << "Usage: telemetry_server [port] [bind address]\n";
        return 1;
    }
    if (argc >= 2)
    {
        const std::string_view argument(argv[1]);
        // The check requires from_chars to consume the full argument.
        // A trailing character or an out of range value fails.
        const auto [end, error] = std::from_chars(argument.data(), argument.data() + argument.size(), port);
        if (error != std::errc{} || end != argument.data() + argument.size() || port < 1 || port > 65535)
        {
            std::cerr << "Port must be an integer from 1 to 65535\n";
            return 1;
        }
    }
    if (argc == 3)
    {
        bind_address = argv[2];
    }

    prometheus::Registry registry;
    IngestMetrics protobuf_metrics = register_format(registry, "protobuf");
    IngestMetrics flatbuffers_metrics = register_format(registry, "flatbuffers");

    httplib::Server svr;

    svr.Get(
        "/health",
        [](const httplib::Request&, httplib::Response& res) { res.set_content("server healthy", "text/plain"); }
    );

    svr.Get(
        "/metrics",
        [&registry](const httplib::Request&, httplib::Response& res)
        {
            const prometheus::TextSerializer serializer;
            res.set_content(serializer.Serialize(registry.Collect()), "text/plain; version=0.0.4");
        }
    );

    svr.Post(
        "/ingest/protobuf",
        [&protobuf_metrics](const httplib::Request& req, httplib::Response& res)
        {
            // Count the request and the body size before the decode, so a failure still counts.
            protobuf_metrics.requests.Increment();
            protobuf_metrics.payload_bytes.Observe(static_cast<double>(req.body.size()));

            // Measure decode time. Protobuf parses the full message.
            const auto decode_start = std::chrono::steady_clock::now();
            telemetry::protobuf::TelemetryBatch batch;
            const bool parsed = batch.ParseFromString(req.body);
            protobuf_metrics.decode_seconds.Observe(seconds_since(decode_start));

            if (!parsed)
            {
                protobuf_metrics.decode_failures.Increment();
                send_invalid_batch(res, "Invalid Protobuf batch");
                return;
            }

            const auto process_start = std::chrono::steady_clock::now();
            const auto result = telemetry::process_batch(batch);
            protobuf_metrics.processing_seconds.Observe(seconds_since(process_start));

            protobuf_metrics.processed.Increment();
            send_summary(res, result);
        }
    );

    svr.Post(
        "/ingest/flatbuffers",
        [&flatbuffers_metrics](const httplib::Request& req, httplib::Response& res)
        {
            // Count the request and the body size before the decode, so a failure still counts.
            flatbuffers_metrics.requests.Increment();
            flatbuffers_metrics.payload_bytes.Observe(static_cast<double>(req.body.size()));

            const auto* data = reinterpret_cast<const std::uint8_t*>(req.body.data());
            const auto decode_start = std::chrono::steady_clock::now();
            flatbuffers::Verifier verifier(data, req.body.size());
            const bool valid = telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier);
            flatbuffers_metrics.decode_seconds.Observe(seconds_since(decode_start));

            if (!valid)
            {
                flatbuffers_metrics.decode_failures.Increment();
                send_invalid_batch(res, "Invalid FlatBuffers batch");
                return;
            }

            // FlatBuffers Get returns a view into the request body buffer.
            // The body bytes stay valid until the handler returns.
            const auto process_start = std::chrono::steady_clock::now();
            const auto* batch = telemetry::flatbuffers::GetTelemetryBatch(data);
            const auto result = telemetry::process_batch(*batch);
            flatbuffers_metrics.processing_seconds.Observe(seconds_since(process_start));

            flatbuffers_metrics.processed.Increment();
            send_summary(res, result);
        }
    );

    std::cout << "Listening on http://" << bind_address << ":" << port << '\n';
    if (!svr.listen(bind_address, port))
    {
        std::cerr << "Failed to start server\n";
        return 1;
    }
}
