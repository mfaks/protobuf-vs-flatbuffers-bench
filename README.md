# Protocol Buffers vs. FlatBuffers Benchmark

[Protocol Buffers](https://protobuf.dev/) (Protobuf) and [FlatBuffers](https://flatbuffers.dev/) are two binary data serialization formats developed by Google to quickly transmit data over a network.

Protobuf uses field tags to serialize structured data for things like Remote Procedure Calls (RPCs). Applications need to deserialize the data by parsing the message into memory objects before reading, which adds CPU and memory overhead from frequent heap allocations for each object. It is commonly used in microservices and [gRPC](https://grpc.io/) APIs.

FlatBuffers was later developed to transfer data without the CPU, allocation, and garbage collection overhead from Protobuf. FlatBuffers lays out data in a flat binary buffer using vtables and relative offsets which allows applications to read fields directly from the raw buffer at the cost of a larger payload size. This is useful for applications with strict latency or memory requirements such as mobile apps, embedded/IoT devices, and high-throughput data pipelines.

Both Protobuf and FlatBuffers are binary serialization formats, but they target different use cases. This project measures the latency, payload size, and memory behavior of both formats in C++ using synthetically generated telemetry batches across four sizes, from 1 to 6,000 records. Latency and payload size were measured with Google Benchmark. CPU hotspots were profiled with Linux `perf`, heap allocation counts for each encode and read with glibc `malloc` probes, memory syscalls with `strace`, and peak heap memory during serialization with Valgrind Massif.

## Results

Compared to Protobuf, which needs to parse and validate an entire message before reading, FlatBuffers reads directly from memory and can access trusted data right away. Across all four batch sizes between 1 and 6,000 records, FlatBuffers reads **11–14× faster** than Protobuf when the input is trusted. If the input is untrusted, FlatBuffers has to run a verifier first to check that all offsets stay in bounds, but still reads **5–8× faster**. In both cases, FlatBuffers reads use **zero heap allocations**, and trusted partial reads take **3.56 ns** even on the largest batch compared to **2,084 µs** for Protobuf.

Because of the massive CPU and memory overhead caused by heap allocations when parsing Protobuf messages, Google built [Protobuf Arenas](https://protobuf.dev/reference/cpp/arenas/) to allocate messages in larger blocks of memory and avoid constant calls to `malloc` and `free`. I found using `google::protobuf::Arena` on the largest batch reduces Protobuf's allocations by **88%** and cuts read and encode latency by about half. Even with arenas, FlatBuffers still has **6–11×** lower read latency on trusted input and **3.4–5×** lower on untrusted input. Protobuf also produces **~2× smaller** serialized payloads than FlatBuffers, and with arenas it serializes the largest batch in **650.5 µs**, matching FlatBuffers at **660.2 µs** even when its buffer is sized up front (presized).

Median results for the largest batch (6,000 records: 1,000 metrics and 5,000 logs), timed with Google Benchmark (5 runs, less than 1.1% coefficient of variation) and counted for heap allocations with glibc `malloc` probes on an AWS EC2 `c7g.xlarge` (Graviton3, GCC 13.3 `-O3`). For scale, 6,000 records is close to the [OpenTelemetry Collector](https://github.com/open-telemetry/opentelemetry-collector/tree/main/processor/batchprocessor) default batch size of 8,192 items, serializing to 306 KB in Protobuf (about a 5-page PDF or web-resolution JPEG) and 624 KB in FlatBuffers:

![Animated read-latency comparison: FlatBuffers reads 6,000 records up to 14x faster than Protobuf](results/latency_balls.svg)

**Reading**

| Metric | Protobuf | Protobuf (arena) | FlatBuffers (trusted) | FlatBuffers (untrusted) |
| :--- | ---: | ---: | ---: | ---: |
| **Full read latency** | 2,189 µs | 1,115 µs | **155 µs** | 272 µs |
| **Partial read latency** | 2,084 µs | 1,008 µs | **3.56 ns** | — |
| **Read heap allocs** | 34,023 | 4,054 | **0** | **0** |

*Untrusted reads run FlatBuffers' verifier across the entire buffer to check that all offsets stay in bounds, so an untrusted partial read cannot skip the rest of the payload; splitting out a separate routing header would break schema consistency with Protobuf.*

**Serialization**

| Metric | Protobuf | Protobuf (arena) | FlatBuffers (default) | FlatBuffers (presized) |
| :--- | ---: | ---: | ---: | ---: |
| **Serialization latency** | 1,520 µs | **651 µs** | 1,170 µs | 660 µs |
| **Serialization heap allocs** | 34,024 | 4,055 | 21 | **6** |
| **Payload size** | **306 KB** | **306 KB** | 624 KB | 624 KB |

*`FlatBuffers (default)` starts with a 1 KB buffer and grows it repeatedly during serialization; `FlatBuffers (presized)` allocates the final ~624 KB buffer up front, avoiding resizes and OS page faults.*

## CPU and Memory Profiling

- **Where Protobuf spends CPU time:** Linux `perf` shows default Protobuf spending at least **60%** of serialization time and **48%** of read time inside `malloc` and `free`, with only **4.5%** spent actually reading fields. Using `Arena` cuts allocations by 88% (`34,024` down to `4,055`) and cuts latency roughly in half.
- **Peak memory usage during serialization:** Valgrind Massif measured similar peak heap usage on 6,000 records, at **3,357 KiB** for Protobuf and **2,978 KiB** for FlatBuffers including the input batch. It should be noted that Protobuf's slowdown came from calling `malloc` and `free` over 34,000 times and not from holding much more memory at once.
- **Cost of verifying untrusted buffers:** Checking an untrusted FlatBuffers buffer accounts for **42.5%** of CPU time increasing a 6,000 record read latency from `155 µs` to `272 µs`. Even with that check though untrusted FlatBuffers reads are **5–8×** faster than default Protobuf (**3.4–5×** faster with arenas).
- **Profiling caught a 6,000-allocation bug in the FlatBuffers serializer:** Early `malloc` probes exposed **6,005** heap allocations per 6,000-record serialization because a temporary `std::vector` was created inside the loop for every metric and log. Reusing one cleared vector dropped presized allocations from `6,005` to **6** and cut serialization latency by **8–15%** with identical output bytes.
- **Why presizing FlatBuffers cuts latency almost in half:** Presizing drops 6,000-record serialization latency from `1,170 µs` to `660 µs`. Without presizing, FlatBuffers grows and frees its ~624 KB buffer on every batch. `strace` showed Linux's `glibc` allocator returning that memory to the OS and then reclaiming it on every run. That triggered about 6 `brk` system calls and 412 page faults per batch and added ~0.64 ms of kernel overhead. Sizing the buffer up front eliminates those page faults; see the [allocator notes](docs/results.md#glibc-allocator-effect-on-large-flatbuffers-encode) for the full logs.

## Limitations

- The benchmark uses deterministic synthetic batches with short strings and small integers. Production logs with longer text would narrow FlatBuffers' ~2× size overhead because both formats store raw string bytes the same way, leaving FlatBuffers' per-field metadata as a smaller share of the payload.
- All timings are single-threaded CPU measurements on a warm cache, collected on one ARM64 Linux machine running `glibc 2.39` and GCC 13.3. Multithreaded workloads or another allocator such as `jemalloc` or `mimalloc` would change both default Protobuf's allocation cost and the OS page-fault overhead seen on default FlatBuffers.
- Valgrind Massif and Memcheck ran before the FlatBuffers vector-reuse fix. Because the temporary vector held one element per loop iteration and was freed right away, peak heap usage barely changed, and post-fix allocation counts were re-measured with `malloc` probes.

## Conclusion

Both Protobuf and FlatBuffers have their use cases depending on whether a workload is bounded by wire size or by read latency and allocator overhead.

- **Protobuf:** best when payload size, network bandwidth, or storage costs matter most. Also useful when the overhead from parsing a full message is acceptable especially when `Arena` can be used in C++ to reduce the heap allocation overhead.
- **FlatBuffers:** best when low read latency, partial-field access without unpacking the full message, or zero-allocation reads matter the most, as long as larger payloads and presized buffers are acceptable.

## Setup and full data

Requires CMake 3.28+, Git, C++20, and `protoc` (`brew install cmake git protobuf` on macOS; `sh scripts/setup_ubuntu.sh` on Ubuntu 24.04).

```bash
sh scripts/run_all.sh checks         # build Release and run correctness checks
sh scripts/run_all.sh benchmarks     # run all 44 Google Benchmark cases
```

Full benchmark tables across all four batch sizes, `perf` profiles, Valgrind Massif peak heap usage, and reproduction steps are in [docs/results.md](docs/results.md).

<details>
<summary>Repository layout</summary>

```text
.
├── README.md                  # Visual summary and setup
├── docs/results.md            # Data appendix: full tables, profiles, protocol, and reproduce steps
├── schemas/                   # telemetry.proto and telemetry.fbs
├── src/                       # Shared telemetry model and Protobuf/FlatBuffers encoders and decoders
├── main.cpp                   # Round trip equality checks and malformed payload rejection tests
├── benchmarks/                # 44 Google Benchmark cases
├── scripts/                   # setup_ubuntu.sh, run_all.sh, and plot_results.py
└── results/                   # Committed JSON, perf/Massif/Valgrind logs, PNGs, and SVGs
```

</details>

## License

MIT License. See [LICENSE](LICENSE).
