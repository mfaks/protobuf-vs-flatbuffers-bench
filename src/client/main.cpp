#include "serialization/flatbuffers_serializer.h"
#include "serialization/protobuf_serializer.h"
#include "telemetry/telemetry_generator.h"
#include "telemetry/telemetry_processing.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <utility>

namespace
{
    bool check_response(httplib::Client &client, const char *path,
                        const std::string &payload, const telemetry::ReadResult &expected)
    {
        // std::string preserves embedded zero bytes in the binary request body.
        const auto response = client.Post(path, payload, "application/octet-stream");
        if (!response)
        {
            std::cerr << path << ": " << httplib::to_string(response.error()) << '\n';
            return false;
        }
        if (response->status != 200 ||
            !response->get_header_value("Content-Type").starts_with("application/json"))
        {
            std::cerr << path << ": expected a JSON response with status 200, got "
                      << response->status << '\n';
            return false;
        }

        try
        {
            const auto body = nlohmann::json::parse(response->body);
            const auto &integers = body.at("integer_sum");
            const auto &metrics = body.at("metric_sum");
            const auto &bytes = body.at("string_byte_sum");
            // Check types before conversion so fractional integers cannot pass.
            if (!integers.is_number_unsigned() || !metrics.is_number() ||
                !bytes.is_number_unsigned() ||
                integers.get<std::uint64_t>() != expected.integer_sum ||
                metrics.get<double>() != expected.metric_sum ||
                bytes.get<std::uint64_t>() != expected.string_byte_sum)
            {
                std::cerr << path << ": processing summary mismatch\n";
                return false;
            }
        }
        catch (const nlohmann::json::exception &error)
        {
            std::cerr << path << ": invalid JSON summary: " << error.what() << '\n';
            return false;
        }
        return true;
    }

    bool check_rejected(httplib::Client &client, const char *path,
                        const std::string &payload, const char *description)
    {
        const auto response = client.Post(path, payload, "application/octet-stream");
        if (!response)
        {
            std::cerr << path << ": " << httplib::to_string(response.error()) << '\n';
            return false;
        }
        if (response->status != 400 ||
            !response->get_header_value("Content-Type").starts_with("application/json"))
        {
            std::cerr << path << ": expected a JSON error with status 400 for "
                      << description << ", got " << response->status << '\n';
            return false;
        }
        try
        {
            const auto body = nlohmann::json::parse(response->body);
            if (!body.at("error").is_string() ||
                body.at("error").get<std::string>().empty())
            {
                std::cerr << path << ": missing error message\n";
                return false;
            }
        }
        catch (const nlohmann::json::exception &error)
        {
            std::cerr << path << ": invalid JSON error: " << error.what() << '\n';
            return false;
        }
        std::cout << "PASS: " << path << " rejects " << description << '\n';
        return true;
    }

    bool check_batch(httplib::Client &client, std::size_t metrics, std::size_t logs)
    {
        const auto batch = telemetry::generate_batch(metrics, logs);
        const auto expected = telemetry::process_batch(batch);
        const bool protobuf_ok = check_response(client, "/ingest/protobuf",
            telemetry::serialize_protobuf(batch), expected);
        const bool flatbuffers_ok = check_response(client, "/ingest/flatbuffers",
            telemetry::serialize_flatbuffers(batch), expected);
        if (protobuf_ok && flatbuffers_ok)
        {
            std::cout << "PASS: " << metrics << " metrics, " << logs << " logs (both formats)\n";
        }
        return protobuf_ok && flatbuffers_ok;
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc > 2)
    {
        std::cerr << "Usage: telemetry_client [http://host:port]\n";
        return 1;
    }
    try
    {
        httplib::Client client(argc == 2 ? argv[1] : "http://127.0.0.1:8080");
        client.set_connection_timeout(3, 0);
        client.set_read_timeout(10, 0);
        client.set_write_timeout(10, 0);
        const std::pair<std::size_t, std::size_t> workloads[] = {
            {1, 0}, {10, 10}, {100, 500}, {1000, 5000},
            {0, 0}, {10, 0}, {0, 10}
        };
        bool passed = true;
        for (const auto &[metrics, logs] : workloads)
        {
            passed = check_batch(client, metrics, logs) && passed;
        }

        // Field zero is invalid; the truncated string claims five bytes but has one.
        passed = check_rejected(client, "/ingest/protobuf", std::string(1, '\0'),
                                "an invalid field tag") && passed;
        passed = check_rejected(client, "/ingest/protobuf", std::string("\x12\x05x", 3),
                                "a truncated string") && passed;
        passed = check_rejected(client, "/ingest/flatbuffers", std::string(8, '\xff'),
                                "an invalid root offset") && passed;
        const auto encoded = telemetry::serialize_flatbuffers(telemetry::generate_batch(1, 0));
        passed = check_rejected(client, "/ingest/flatbuffers", encoded.substr(0, 3),
                                "a truncated buffer") && passed;

        // A valid request after the failures checks that the server still processes work.
        passed = check_batch(client, 1, 0) && passed;
        std::cout << (passed ? "All ingestion checks passed\n" : "Ingestion checks failed\n");
        return passed ? 0 : 1;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Client failed: " << error.what() << '\n';
        return 1;
    }
}
