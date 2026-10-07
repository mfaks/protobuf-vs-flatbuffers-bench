#include "serialization/flatbuffers_serializer.h"
#include "serialization/protobuf_serializer.h"
#include "telemetry/telemetry_generator.h"
#include "telemetry/telemetry_processing.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>

namespace
{
    // Post a batch and compare the returned summary with the expected result.
    // The payload string preserves embedded zeros in the binary body.
    bool check_response(
        httplib::Client& client,
        const char* path,
        const std::string& payload,
        const telemetry::ReadResult& expected,
        double* round_trip_ms
    )
    {
        const auto request_start = std::chrono::steady_clock::now();
        const auto response = client.Post(path, payload, "application/octet-stream");
        const auto round_trip =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - request_start).count();
        if (!response)
        {
            std::cerr << path << ": " << httplib::to_string(response.error()) << '\n';
            return false;
        }
        if (response->status != 200 || !response->get_header_value("Content-Type").starts_with("application/json"))
        {
            std::cerr << path << ": expected a JSON response with status 200, got " << response->status << '\n';
            return false;
        }

        try
        {
            const auto body = nlohmann::json::parse(response->body);
            const auto& integers = body.at("integer_sum");
            const auto& metrics = body.at("metric_sum");
            const auto& bytes = body.at("string_byte_sum");
            // The type checks reject fractional or negative values before conversion to unsigned sums.
            if (!integers.is_number_unsigned() || !metrics.is_number() || !bytes.is_number_unsigned() ||
                integers.get<std::uint64_t>() != expected.integer_sum || metrics.get<double>() != expected.metric_sum ||
                bytes.get<std::uint64_t>() != expected.string_byte_sum)
            {
                std::cerr << path << ": processing summary mismatch\n";
                return false;
            }
        }
        catch (const nlohmann::json::exception& error)
        {
            std::cerr << path << ": invalid JSON summary: " << error.what() << '\n';
            return false;
        }
        *round_trip_ms = round_trip;
        return true;
    }

    // Post a malformed payload and confirm that the server rejects it.
    // The server must answer with status 400 and a JSON error message.
    bool check_rejected(httplib::Client& client, const char* path, const std::string& payload, const char* description)
    {
        const auto response = client.Post(path, payload, "application/octet-stream");
        if (!response)
        {
            std::cerr << path << ": " << httplib::to_string(response.error()) << '\n';
            return false;
        }
        if (response->status != 400 || !response->get_header_value("Content-Type").starts_with("application/json"))
        {
            std::cerr << path << ": expected a JSON error with status 400 for " << description << ", got "
                      << response->status << '\n';
            return false;
        }
        try
        {
            const auto body = nlohmann::json::parse(response->body);
            if (!body.at("error").is_string() || body.at("error").get<std::string>().empty())
            {
                std::cerr << path << ": missing error message\n";
                return false;
            }
        }
        catch (const nlohmann::json::exception& error)
        {
            std::cerr << path << ": invalid JSON error: " << error.what() << '\n';
            return false;
        }
        std::cout << "PASS: " << path << " rejects " << description << '\n';
        return true;
    }

    // Check one batch size against the server for both formats from the same input.
    // The function returns true only if both formats match the expected result.
    bool check_batch(httplib::Client& client, std::size_t metrics, std::size_t logs)
    {
        const auto batch = telemetry::generate_batch(metrics, logs);
        const auto expected = telemetry::process_batch(batch);
        double protobuf_ms = 0.0;
        double flatbuffers_ms = 0.0;
        const bool protobuf_ok =
            check_response(client, "/ingest/protobuf", telemetry::serialize_protobuf(batch), expected, &protobuf_ms);
        const bool flatbuffers_ok = check_response(
            client, "/ingest/flatbuffers", telemetry::serialize_flatbuffers(batch), expected, &flatbuffers_ms
        );
        if (protobuf_ok && flatbuffers_ok)
        {
            std::cout << "PASS: " << metrics << " metrics, " << logs << " logs (both formats), "
                      << "round trip: protobuf " << std::fixed << std::setprecision(2) << protobuf_ms
                      << " ms, flatbuffers " << flatbuffers_ms << " ms\n";
        }
        return protobuf_ok && flatbuffers_ok;
    }
} // namespace

int main(int argc, char** argv)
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
        // Each pair sets the metric count and the log count for one request.
        const std::pair<std::size_t, std::size_t> workloads[] = {{1, 0}, {10, 10}, {100, 500}, {1000, 5000},
                                                                 {0, 0}, {10, 0},  {0, 10}};
        bool passed = true;
        for (const auto& [metrics, logs] : workloads)
        {
            passed = check_batch(client, metrics, logs) && passed;
        }

        // A field tag of zero is invalid, so this byte must fail to parse.
        passed = check_rejected(client, "/ingest/protobuf", std::string(1, '\0'), "an invalid field tag") && passed;

        // The length prefix declares five bytes, but the payload holds only one byte.
        passed =
            check_rejected(client, "/ingest/protobuf", std::string("\x12\x05x", 3), "a truncated string") && passed;

        // The root offset is a 32-bit value. Eight 0xFF bytes give an offset outside the buffer.
        passed =
            check_rejected(client, "/ingest/flatbuffers", std::string(8, '\xff'), "an invalid root offset") && passed;

        // Cut the valid buffer after three bytes. Verification must reject the short buffer.
        const auto encoded = telemetry::serialize_flatbuffers(telemetry::generate_batch(1, 0));
        passed = check_rejected(client, "/ingest/flatbuffers", encoded.substr(0, 3), "a truncated buffer") && passed;

        // A valid request after the failures confirms that the server can still process requests.
        passed = check_batch(client, 1, 0) && passed;
        std::cout << (passed ? "All ingestion checks passed\n" : "Ingestion checks failed\n");

        return passed ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << "Client failed: " << error.what() << '\n';
        return 1;
    }
}
