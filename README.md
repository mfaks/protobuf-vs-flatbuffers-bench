# Protocol Buffers vs. FlatBuffers Benchmark

[Protocol Buffers](https://protobuf.dev/) (Protobuf) and [FlatBuffers](https://flatbuffers.dev/) are two binary serialization formats from Google that make opposite trade-offs. Protobuf encodes data compactly using field tags. That keeps payloads small, but applications have to parse the message into heap-allocated objects before reading it. FlatBuffers stores data in an aligned binary buffer using vtables and relative offsets. Applications can read fields straight from the raw buffer with zero allocations, though payloads are larger and buffers have to be built bottom-up and stay immutable.

This project benchmarks latency, payload size, and memory behavior for both formats in C++ on synthetic telemetry batches from 1 to 6,000 records. Latency and payload size were measured with Google Benchmark. CPU hotspots were profiled with Linux `perf`, heap allocation counts with glibc `malloc` probes, memory syscalls with `strace`, and peak heap memory with Valgrind Massif.

## Results

Across all four batch sizes between 1 and 6,000 records, FlatBuffers reads **11–14× faster** than default Protobuf on trusted input. On untrusted input, FlatBuffers runs a verifier first to check that all offsets stay in bounds and still reads **5–8× faster**. In both cases, FlatBuffers reads use **zero heap allocations**. Trusted partial reads take **3.56 ns** even on the largest batch compared to **2,084 µs** for Protobuf, which parses the full message first.

I found using [`google::protobuf::Arena`](https://protobuf.dev/reference/cpp/arenas/) on the largest batch cuts Protobuf's allocations by **88%** and cuts read and encode latency roughly in half. Even with arenas, FlatBuffers still reads **6–11×** faster on trusted input and **3.4–5×** faster on untrusted input. Protobuf produces **~2× smaller** payloads, and with arenas it serializes the largest batch in **651 µs**. That matches presized FlatBuffers at **660 µs**.

Median results for the largest batch (6,000 records: 1,000 metrics and 5,000 logs), timed with Google Benchmark (5 runs, less than 1.1% coefficient of variation) on an AWS EC2 `c7g.xlarge` (Graviton3, GCC 13.3 `-O3`). For scale, 6,000 records is close to the [OpenTelemetry Collector](https://github.com/open-telemetry/opentelemetry-collector/tree/main/processor/batchprocessor) default batch size of 8,192 items. It serializes to 306 KB in Protobuf and 624 KB in FlatBuffers:

![Animated read-latency comparison: FlatBuffers reads 6,000 records up to 14x faster than Protobuf](results/latency_balls.svg)

**Reading**

| Metric | Protobuf | Protobuf (arena) | FlatBuffers (trusted) | FlatBuffers (untrusted) |
| :--- | ---: | ---: | ---: | ---: |
| **Full read latency** | 2,189 µs | 1,115 µs | **155 µs** | 272 µs |
| **Partial read latency** | 2,084 µs | 1,008 µs | **3.56 ns** | — |
| **Read heap allocs** | 34,023 | 4,054 | **0** | **0** |

*Untrusted reads run FlatBuffers' verifier across the entire buffer to check bounds, so an untrusted partial read cannot skip the rest of the payload. Splitting out a separate routing header would break schema consistency with Protobuf. Protobuf arena reads still make 4,054 heap allocations mostly because 4,000 log messages exceed `libstdc++`'s 15-byte small-string optimization and allocate their string buffers on the heap.*

**Serialization**

| Metric | Protobuf | Protobuf (arena) | FlatBuffers (default) | FlatBuffers (presized) |
| :--- | ---: | ---: | ---: | ---: |
| **Serialization latency** | 1,520 µs | **651 µs** | 1,170 µs | 660 µs |
| **Serialization heap allocs** | 34,024 | 4,055 | 21 | **6** |
| **Payload size** | **306 KB** | **306 KB** | 624 KB | 624 KB |

*`FlatBuffers (default)` starts with a 1 KB buffer and grows it repeatedly during serialization. `FlatBuffers (presized)` allocates the ~624 KB buffer up front to avoid repeated resizes and OS page faults.*

## CPU and Memory Profiling

- **Where Protobuf spends CPU time:** Linux `perf` shows default Protobuf spending at least **60%** of serialization time and **48%** of read time inside `malloc` and `free`, with only **4.5%** spent actually reading fields. With `Arena`, `malloc` and `free` drop to **16%** of encode time, leaving string copies (**11%**) and UTF-8 validation (**11%**) as the next biggest costs.
- **Peak memory usage during serialization:** Valgrind Massif (Debug build, including the input batch and harness) measured similar peak heap usage on 6,000 records at **3,357 KiB** for Protobuf and **2,978 KiB** for FlatBuffers. Protobuf's slowdown came from calling `malloc` and `free` over 34,000 times and not from holding much more memory at once.
- **Cost of verifying untrusted buffers:** Checking an untrusted FlatBuffers buffer accounts for **42.5%** of CPU time and raises 6,000-record read latency from `155 µs` to `272 µs`.
- **Profiling caught a 6,000-allocation bug in the FlatBuffers serializer:** Early `malloc` probes exposed **6,005** heap allocations per 6,000-record serialization because a temporary `std::vector` was created inside the loop for every metric and log. Reusing one cleared vector dropped presized allocations from `6,005` to **6** and cut serialization latency by **8–15%** with identical output bytes.
- **Why default FlatBuffers encode is slower on Linux `glibc`:** Presizing drops 6,000-record serialization latency from `1,170 µs` to `660 µs`, but the gap comes from `glibc`'s allocator behavior. On the grow-and-free pattern of the default builder, `strace` showed `glibc` returning memory to the OS and reclaiming it on every batch (~6 `brk` syscalls and 412 page faults, adding ~0.64 ms of kernel overhead). Raising `glibc`'s `mmap_threshold` and `trim_threshold` brings default encode down to `680 µs`. Sizing the buffer up front or reusing a `FlatBufferBuilder` via `Clear()` avoids those page faults under default settings. See the [allocator notes](docs/results.md#glibc-allocator-effect-on-large-flatbuffers-encode) for the full logs.

## Limitations

- The benchmark uses synthetic batches with short strings, small integers, and no compression. Real logs with longer text or network compression (such as `zstd` or `gzip`) would narrow FlatBuffers' ~2× size overhead because raw string bytes take the same space in both formats and padding compresses well. In compressed pipelines, compression CPU cost can also outweigh serialization differences.
- Each encode creates a fresh Protobuf `Arena` or `FlatBufferBuilder` instead of reusing them across batches, and the FlatBuffers encoder copies its finished buffer into a `std::string`. Production services typically reuse builders and arenas and send FlatBuffers' raw buffer directly, which would lower serialization latency for both formats.
- Proto3 validates UTF-8 on every `string` field during encode and parse (4–11% of CPU time in these runs). FlatBuffers' verifier checks buffer bounds and string terminators but does not validate UTF-8, so Protobuf is doing extra work that FlatBuffers skips.
- All timings are single-threaded CPU measurements on a warm cache, collected on one ARM64 Linux machine running `glibc 2.39` and GCC 13.3. Multithreaded workloads or another allocator such as `jemalloc` or `mimalloc` would change both default Protobuf's allocation cost and the OS page-fault overhead seen on default FlatBuffers.

## Trade-offs and Recommendations

- **Protobuf:** best when payload size, network bandwidth, or storage costs matter most and full-message parsing overhead is acceptable. In C++, using `Arena` cuts most of the heap allocation cost.
- **FlatBuffers:** best when low read latency, partial-field access without unpacking the full message, or zero-allocation reads matter most. You trade that for larger uncompressed payloads, immutable bottom-up construction, and reusing or presizing buffers on `glibc`.

## Setup and Full Data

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
