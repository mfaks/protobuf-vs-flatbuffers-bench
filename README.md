# Protobuf vs FlatBuffers Telemetry Benchmark

[Summary](#summary) • [Results](#results) • [Method](#method) • [Limitations](#limitations) • [Build](#build) • [Run](#run) • [Service](#service)

This project compares the speed and size of two data serialization formats created by Google, [Protocol Buffers](https://protobuf.dev/) and [FlatBuffers](https://flatbuffers.dev/), for one telemetry data model.

It measures the time it takes to encode and read a batch of telemetry. In addition, a small HTTP service built with [cpp-httplib](https://github.com/yhirose/cpp-httplib) exports Prometheus metrics for request rate, decode failures, payload size, and decode and processing latency. A Grafana dashboard visualizes these metrics.

## Summary

Each workload is one telemetry batch, from Tiny (1 metric, 0 logs) to Large (1,000 metrics and 5,000 logs). The [workload table](#workloads) lists all four.

- **Encode speed:** FlatBuffers encodes ~1.1–1.9× faster than default Protobuf. With arena allocation, Protobuf encodes ~1.2–1.5× faster than FlatBuffers at Small, Medium, and Large, and FlatBuffers stays faster only at Tiny. Default Protobuf allocates every message and string separately, while an arena allocates them in large blocks and frees them in one step.
- **Payload size:** The Protobuf payload is approximately half the size of the FlatBuffers payload, and about a third at Tiny, where FlatBuffers' fixed per-buffer overhead dominates. Protobuf stores integers as variable-length numbers without padding, while FlatBuffers stores fixed-size, aligned fields plus offset tables that make in-place reads possible.
- **Full read:** For trusted input, a full FlatBuffers read is ~6–11× faster than an arena Protobuf parse and full read, and ~11–14× faster than default Protobuf, because Protobuf creates an object for every message and string before any field can be read. For untrusted input, verify + full read is ~3.5–5× faster than arena Protobuf and ~5–8× faster than default Protobuf. Use the untrusted-input arena ratio for a server that receives data from a network.
- **Partial read:** A partial FlatBuffers read stays near 3.6 ns for all workloads because it reads the buffer in place. Protobuf's partial read costs 85–95% of its full read, with or without an arena, because it must parse the full message first.
- **Encode memory:** Encode heap peaks are similar at Medium. At Large, FlatBuffers encode peaks ~11% lower. Both encoders request almost the same heap, and the difference is allocator overhead, which grows with the number of allocations.
- **Allocator sensitivity:** At Large, the default FlatBuffers encode takes 0.79–1.42 ms, depending on how earlier benchmarks in the same process left the glibc allocator. A builder presized to the payload size never grows its buffer and stays at 0.76 ms.
- **Correctness:** The field-by-field checks pass for all workloads, including empty, metrics-only, and logs-only batches. The arena encode produces the same bytes as the default encode. Valgrind memcheck reports 0 errors and no leaks on these checks.

## Results

All results come from one AWS EC2 `c7g.xlarge` instance (Graviton3, 4 Neoverse-V1 cores, one thread per core) with Ubuntu 24.04, GCC 13.3, Protobuf 36.2 built from source, and a Release build (`-O3 -DNDEBUG`).
The benchmark process was pinned to one core with `taskset`, and Google Benchmark disabled address-space randomization (ASLR) for more repeatable timings.
Google Benchmark v1.9.5 ran 5 repetitions per case. The tables show the median CPU time. The run-to-run variation (coefficient of variation) is 0.75% or less for all 44 cases, much smaller than the differences between the formats.
The raw data is in `results/benchmarks-20261103-042103.json`, and the CPU details are in `results/lscpu.txt`.

### Workloads

| Name | Metrics | Logs |
| --- | --- | --- |
| Tiny | 1 | 0 |
| Small | 10 | 10 |
| Medium | 100 | 500 |
| Large | 1,000 | 5,000 |

### Encode

| Workload | Protobuf | Protobuf (arena) | FlatBuffers | Protobuf bytes | FlatBuffers bytes |
| --- | --- | --- | --- | --- | --- |
| Tiny | 0.274 µs | 0.288 µs | 0.260 µs | 63 | 192 |
| Small | 3.78 µs | 2.20 µs | 2.96 µs | 958 | 2,072 |
| Medium | 139.5 µs | 53.3 µs | 79.8 µs | 29,998 | 59,352 |
| Large | 1,524 µs | 652.8 µs | 791.1 µs | 305,798 | 624,152 |

The FlatBuffers Large time depends on allocator state. glibc serves large blocks with `mmap` until the process frees one, then raises its threshold and reuses heap memory. The default builder grows its buffer to ~600 KB, so its Large encode took 0.79 ms in the full run, 1.27 ms with only the Large cases, and 1.42 ms alone. With the glibc threshold fixed high, it took 0.79 ms alone. A builder presized to the payload size took 0.76 ms in every run. The measurements are in `results/large-encode-allocator-20261103.txt`.

### Partial read

A partial read reads the batch ID and the first metric value.

| Workload | Protobuf (parse + partial) | Protobuf (arena) | FlatBuffers (partial) |
| --- | --- | --- | --- |
| Tiny | 0.332 µs | 0.324 µs | 3.55 ns |
| Small | 5.14 µs | 3.38 µs | 3.56 ns |
| Medium | 180.6 µs | 80.6 µs | 3.56 ns |
| Large | 2,108 µs | 1,030 µs | 3.56 ns |

### Full read

A full read reads every field, including string contents and nested attributes.
The verify + full read column adds FlatBuffers verification in each iteration, which a server needs for untrusted input.

| Workload | Protobuf (parse + full) | Protobuf (arena) | FlatBuffers (full) | FlatBuffers (verify + full) |
| --- | --- | --- | --- | --- |
| Tiny | 0.356 µs | 0.352 µs | 32.4 ns | 70.9 ns |
| Small | 5.52 µs | 3.78 µs | 466 ns | 892 ns |
| Medium | 195.4 µs | 95.2 µs | 15.5 µs | 26.9 µs |
| Large | 2,218 µs | 1,137 µs | 155.8 µs | 270.1 µs |

Verification multiplies the FlatBuffers full-read time by 1.7–2.2×, because the verifier checks every offset and length in the buffer, which touches about as much data as the full read.

### Peak encode heap

Valgrind Massif profiled both default encoders at every workload on the same instance, using a Debug build.
The table shows each profile's peak heap in KiB, including allocator overhead, the generated input batch, and the benchmark harness.
Both cases show the same peak at Tiny and Small because the fixed baseline (102.4 KiB) exceeds the encoder's own usage.
The full profiles are in `results/massif-*.txt`.

| Case | Tiny | Small | Medium | Large |
| --- | --- | --- | --- | --- |
| Encode Protobuf | 102.4 | 102.4 | 379.4 | 3,357.4 |
| Encode FlatBuffers | 102.4 | 102.4 | 374.9 | 2,978.2 |

## Method

The correctness checks also cover empty batches and batches with metrics only or logs only.

### Measurement

- The generator makes the input before the timed loop starts. All iterations use the same input and measure performance with warm caches.
- Encode benchmarks measure the full encode, the allocation, and the cleanup. A FlatBuffers encode also copies the completed buffer into the returned string.
- Protobuf read benchmarks parse a fresh message in each iteration. The arena cases create and destroy a Protobuf arena in each iteration, for both encode and read. FlatBuffers read benchmarks access the root and read fields in place. Protobuf parsing copies string data into the message, but neither read loop copies strings.
- FlatBuffers read benchmarks verify the buffer one time before the timed loop. They show the read cost for trusted input. The verify + full read benchmark verifies in each iteration. It shows the read cost for untrusted input.
- Full reads sum all numeric values and string bytes to touch every field.
- The script sets no warm-up time. Each read case does one untimed read before the timed loop starts.
- The payload size is the size of the serialized output.

## Limitations

- The data is synthetic, with short strings and small integers. Real data would change the sizes and ratios.
- No CPU profile was taken. The explanations of the timings are reasoning, not measurement. The exception is the Large encode allocator effect: its time changed between runs, so a targeted experiment isolated the cause.
- Heap profiles cover encode only. Read benchmarks reach their heap peak during setup, so read memory was not measured.
- The network test checks correctness, not speed. It sends one request per workload, without repetitions or a fixed request rate, and HTTP overhead dominates its round-trip times.

## Future work

- Add a workload built from real telemetry with longer strings and realistic values.
- Profile the read and encode cases with `perf` on the same instance type to measure the explanations.
- Count heap allocations inside the timed loop to measure read memory.
- Run a load test at a fixed request rate with percentiles for each workload.
- Repeat the benchmarks on an x86 instance to compare results on another CPU architecture.

## Repository layout

<details>
<summary>Show the repository layout</summary>

| Path | Contents |
| --- | --- |
| `main.cpp` | Correctness checks that decode both formats and compare every field with the original batch |
| `benchmarks/` | [Google Benchmark](https://github.com/google/benchmark) cases |
| `src/telemetry/` | Shared C++ model (batch, metrics, logs, attributes), generator, and processing |
| `src/serialization/` | Protobuf and FlatBuffers serializers |
| `src/server/` | HTTP ingestion server |
| `src/client/` | End-to-end client checks |
| `schemas/` | Protobuf and FlatBuffers schemas |
| `scripts/run_all.sh` | Build and measurement entry point |
| `prometheus/`, `grafana/` | Monitoring configuration |
| `Dockerfile` | Development image with Valgrind |
| `Dockerfile.release` | Release image |
| `results/` | Saved output files |
| `docs/img/` | Dashboard screenshots |

</details>

## Build

The build needs CMake 3.28 or newer, Git, a C++20 compiler, and an installed Protobuf package with `protoc`.
The first configuration needs network access to download the other dependencies at fixed versions.

On macOS, run `brew install cmake git protobuf`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Run

```
sh scripts/run_all.sh
```

With no arguments, the script builds the project and runs `checks`, `benchmarks`, and `valgrind`.
Pass one or more subcommands to run only those steps:

- `sh scripts/run_all.sh checks` — build, correctness checks, and server/client round trip
- `sh scripts/run_all.sh benchmarks` — 44 benchmark cases and an environment record
- `sh scripts/run_all.sh valgrind` — Debug build and Valgrind memcheck (Linux)
- `sh scripts/run_all.sh massif` — Valgrind memcheck and 8 Massif heap profiles, both encoders for every workload (Linux)

On Linux, pin the benchmarks to one core: `taskset -c 3 sh scripts/run_all.sh benchmarks`.

To run the executables directly, use:

- `./build/telemetry_benchmark` — correctness checks
- `./build/telemetry_benchmarks` — Google Benchmark cases
- `./build/telemetry_server 8080 0.0.0.0` — HTTP server
- `./build/telemetry_client http://127.0.0.1:8080` — client checks

## Dependencies

<details>
<summary>Show the dependencies</summary>

| Dependency | Version | Purpose |
| --- | --- | --- |
| Protobuf | installed package | First serialization format |
| FlatBuffers | v25.12.19 | Second serialization format |
| Google Benchmark | v1.9.5 | Microbenchmark harness |
| cpp-httplib | v0.59.0 | HTTP server and client |
| nlohmann/json | v3.12.0 | JSON responses |
| prometheus-cpp | v1.3.0 (core only) | Metrics counters and histograms |
| Prometheus | v2.54.1 | Metrics store (Docker) |
| Grafana | v11.2.0 | Dashboard (Docker) |

</details>

## Service

Copy `.env.example` to `.env` and set `GRAFANA_PASSWORD`.
Then start the server, followed by Prometheus and Grafana.

```
cp .env.example .env
./build/telemetry_server 8080 0.0.0.0
docker compose up -d
```

Grafana is at `http://localhost:3000` and Prometheus is at `http://localhost:9090`.
The server exposes `/metrics` on port 8080.
Ports 8080 and 9090 have no authentication and 3000 has only a password. All three listen on every interface so Prometheus in Docker can reach the server; firewall them on a shared network.

### Dashboard

<details>
<summary>Show the dashboard screenshots</summary>

The images below come from one local run of the client against the server, with the standard workloads and malformed payloads that the server should reject.

![Ingestion rate, processed rate, decode failures, and payload size](docs/img/dashboard-ingestion-overview.png)

The p95 FlatBuffers payload is larger than the p95 Protobuf payload, which matches the encode results. The decode failures come from the malformed payloads, which the server rejects.
The p50 lines sit near zero because about half of each client loop is Tiny, empty, or malformed requests, so p95 reflects the Large batches. Both formats get the same request rate, so their rate lines overlap.

![Decode and processing latency percentiles for both formats](docs/img/dashboard-latency-percentiles.png)

Protobuf parse time is in milliseconds and FlatBuffers verify time is in microseconds, which agrees with the read benchmarks. The processing panels show the field read time after validation.

Rates depend on the client loop and the machine load. Compare latency ratios, not rates, with the Results section.

</details>
