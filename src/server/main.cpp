#include "telemetry.pb.h"
#include "telemetry_generated.h"
#include "telemetry/telemetry_processing.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <charconv>
#include <iostream>
#include <string_view>

namespace
{
    // Return the same JSON body shape for success and error responses.
    void send_json(httplib::Response &res, int status, const nlohmann::json &body)
    {
        res.status = status;
        res.set_content(body.dump(), "application/json");
    }

    void send_summary(httplib::Response &res, const telemetry::ReadResult &result)
    {
        send_json(res, 200, {
            {"integer_sum", result.integer_sum},
            {"metric_sum", result.metric_sum},
            {"string_byte_sum", result.string_byte_sum}
        });
    }

    void send_invalid_batch(httplib::Response &res, const char *message)
    {
        send_json(res, 400, {{"error", message}});
    }
} // namespace

int main(int argc, char **argv)
{
    int port = 8080;
    if (argc > 2)
    {
        std::cerr << "Usage: telemetry_server [port]\n";
        return 1;
    }
    if (argc == 2)
    {
        const std::string_view argument(argv[1]);
        const auto [end, error] = std::from_chars(argument.data(),
            argument.data() + argument.size(), port);
        if (error != std::errc{} || end != argument.data() + argument.size() ||
            port < 1 || port > 65535)
        {
            std::cerr << "Port must be an integer from 1 to 65535\n";
            return 1;
        }
    }
    httplib::Server svr;

    svr.Get("/health", [](const httplib::Request &, httplib::Response &res)
    {
        res.set_content("server healthy", "text/plain");
    });

    svr.Post("/ingest/protobuf", [](const httplib::Request &req, httplib::Response &res)
    {
        telemetry::protobuf::TelemetryBatch batch;
        if (!batch.ParseFromString(req.body))
        {
            send_invalid_batch(res, "Invalid Protobuf batch");
            return;
        }

        send_summary(res, telemetry::process_batch(batch));
    });

    svr.Post("/ingest/flatbuffers", [](const httplib::Request &req, httplib::Response &res)
    {
        const auto *data = reinterpret_cast<const std::uint8_t *>(req.body.data());
        flatbuffers::Verifier verifier(data, req.body.size());

        if (!telemetry::flatbuffers::VerifyTelemetryBatchBuffer(verifier))
        {
            send_invalid_batch(res, "Invalid FlatBuffers batch");
            return;
        }

        const auto *batch = telemetry::flatbuffers::GetTelemetryBatch(data);
        send_summary(res, telemetry::process_batch(*batch));
    });

    std::cout << "Listening on http://127.0.0.1:" << port << '\n';
    if (!svr.listen("127.0.0.1", port))
    {
        std::cerr << "Failed to start server\n";
        return 1;
    }
}
