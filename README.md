# protobuf-vs-flatbuffers-bench

How much faster is zero-copy deserialization when a telemetry pipeline encodes and reads thousands of metrics and logs per batch? What does that speed cost in wire size, buffer verification, and allocator behavior?

This benchmark compares [Protocol Buffers](https://protobuf.dev/) and [FlatBuffers](https://flatbuffers.dev/) in C++ on one telemetry data model. It runs four batch sizes ranging from Tiny (1 metric, 0 logs) to Large (1,000 metrics, 5,000 logs). Google Benchmark records median CPU times for every case. Linux `perf` CPU profiles, glibc `malloc` allocation counts, `strace` syscall traces, and Valgrind Massif heap profiles show *why* each format wins or loses.

## What this benchmark measures

- **Encode:** converting an in-memory telemetry batch into a serialized byte buffer ready to send over a network or write to disk.
- **Protobuf arena allocation:** pre-allocating one shared memory region (`google::protobuf::Arena`) for all objects in a batch, then freeing it in one step instead of calling `malloc` and `free` for every nested field.
- **FlatBuffers presized builder:** initializing the FlatBuffers builder with the expected buffer size upfront so it does not repeatedly reallocate and grow as fields are written.
- **Full read vs. partial read:** a full read traverses every metric, log, string, and attribute in the batch. A partial read pulls only the batch ID and the first metric value.
- **Trusted vs. untrusted input:** trusted input comes from an internal, controlled source (such as the same process or internal storage), so FlatBuffers can read the buffer directly. Untrusted input arrives over a network from an external sender and could be malformed or maliciously crafted, so FlatBuffers needs to run its buffer verifier to check offsets and bounds before reading.

## Results

FlatBuffers reads **6 to 14× faster** than Protobuf on trusted input and **3.4 to 8× faster** when verifying untrusted network input. Its reads make **zero heap allocations**, and partial reads stay at **3.5 ns** regardless of batch size. Protobuf wins on wire size with **~2× smaller** payloads (3× at Tiny). With arena allocation, Protobuf also ties a presized FlatBuffers builder on Large encode (650 µs vs. 660 µs).

### Latency and heap allocations

Default Protobuf spends at least **60%** of its Large encode time and **48%** of its Large parse-and-read time inside glibc `malloc` and `free`. That comes from 34,024 heap allocations per operation. Reading the actual fields only takes 4.5% of total parse time. Adding a Protobuf arena cuts allocations by 88% (to 4,055) and halves both encode and read latency. FlatBuffers reads allocate nothing because they traverse aligned offset tables directly in the wire buffer.

![FlatBuffers reads 4–14x faster with zero heap allocations; presized encode ties Protobuf arena](results/summary.png)

Median CPU time and deterministic heap allocation counts on the Large workload (AWS EC2 `c7g.xlarge`, Graviton3, GCC 13.3 `-O3`, 5 repetitions, run-to-run variation <= 1.09%).

| Operation (Large: 1,000 metrics, 5,000 logs) | Protobuf | Protobuf (arena) | FlatBuffers | FlatBuffers (presized / verified) |
| :--- | ---: | ---: | ---: | ---: |
| Encode latency | 1,520 µs | **650.5 µs** | 1,170 µs | 660.2 µs (presized) |
| Full read latency | 2,189 µs | 1,115 µs | **155.2 µs** | 271.8 µs (verify + full) |
| Partial read latency | 2,084 µs | 1,008 µs | **3.56 ns** | n/a |
| Heap allocations (encode / read) | 34,024 / 34,023 | 4,055 / 4,054 | 21 / **0** | **6** / **0** |
| Serialized payload size | **305,798 B** | **305,798 B** | 624,152 B | 624,152 B |

For an untrusted network payload, FlatBuffers needs to run its buffer verifier on every read to check offsets and bounds before traversing the buffer. Verifying the buffer adds 1.75 to 2.2× overhead (42.5% of CPU samples at Large). Even with verification, a verified full read still beats arena Protobuf by 3.4 to 5×. Full Tiny, Small, Medium, and Large tables, `perf` breakdowns, and Massif peak heap profiles are in [docs/results.md](docs/results.md#results).

### Two surprises profiling uncovered

1. Allocation profiling flagged 6,005 heap allocations per Large FlatBuffers encode where the format itself only needed a few. The benchmark encoder was constructing a fresh `std::vector` of attribute offsets for every metric and log. Reusing one cleared vector dropped presized allocations from **6,005 to 6** and cut FlatBuffers encode time by **8 to 15%** across Small, Medium, and Large with byte-identical output.
2. The default FlatBuffers builder grows to ~600 KB and frees its buffer after every Large encode. Under glibc defaults, the allocator returns that memory to the kernel each time and faults it back in on the next encode. That causes ~6 `brk` syscalls and 412 page faults, which adds ~0.64 ms of kernel time. Presizing the builder eliminates buffer growth and page faults. Large encode then holds steady at **0.66 ms** (see [glibc allocator effect](docs/results.md#why-default-flatbuffers-slows-down-at-large-glibc-allocator-effect)).

![Payload size ratio and FlatBuffers encoder fix speedup](results/payload_and_fix.png)

Left: Protobuf stays 2 to 3× smaller on the wire because it packs variable-length integers without alignment padding. Right: reusing one attribute vector cuts FlatBuffers encode latency 8 to 15% across Small, Medium, and Large.

## Limitations

- Inputs are synthetic batches with short strings and small integers. Production telemetry with longer strings would shift wire sizes and ratios.
- Timings reflect glibc 2.39 and GCC 13.3 on one ARM64 machine (`c7g.xlarge`). Another allocator (such as jemalloc or mimalloc) would change default Protobuf most and alter the Large FlatBuffers trim behavior.
- Results measure single-threaded per-operation CPU time with warm caches, not multi-threaded request latency.
- Peak encode heap profiles (Valgrind Massif) and Valgrind memcheck logs were recorded before the encoder vector-reuse fix. Peak read bytes were not measured separately from allocation counts.

## How it works

- [`schemas/telemetry.proto`](schemas/telemetry.proto) and [`schemas/telemetry.fbs`](schemas/telemetry.fbs) define the same telemetry batch schema (metrics, logs, and nested key-value attributes).
- [`src/serialization/`](src/serialization/) implements default and arena Protobuf encoders and decoders alongside default and presized FlatBuffers encoders and trusted/verified readers.
- [`main.cpp`](main.cpp) verifies field-by-field round-trip equality across all workloads (including empty, metrics-only, and logs-only batches). It also checks that four malformed payloads are rejected.
- [`benchmarks/`](benchmarks/) runs 44 Google Benchmark cases. [`scripts/run_all.sh`](scripts/run_all.sh) automates Release builds, checks, benchmarks, Valgrind, and Linux `perf`/`strace` profiling.

See [docs/results.md](docs/results.md) for all benchmark tables, `perf` profiles, Massif heap peaks, methodology, and reproduction commands.

## Setup

Requires CMake 3.28+, Git, a C++20 compiler, and `protoc`. On macOS, run `brew install cmake git protobuf`. On Ubuntu 24.04, run `sh scripts/setup_ubuntu.sh`.

```bash
sh scripts/run_all.sh checks         # build Release and run correctness checks
sh scripts/run_all.sh benchmarks     # run all 44 Google Benchmark cases
git config core.hooksPath .githooks  # optional: run checks before commits
```

See [Reproduce](docs/results.md#reproduce) for core pinning (`taskset`), Linux `perf`/Valgrind profiling, and chart regeneration (`python3 scripts/plot_results.py`).

<details>
<summary>Repository layout</summary>

```text
.
├── README.md                  # Executive summary and setup
├── docs/results.md            # Short-paper report: full tables, profiles, method, and reproduce steps
├── LICENSE                    # MIT License
├── CMakeLists.txt             # C++20 build and pinned FetchContent dependencies
├── main.cpp                   # Field-by-field correctness checks and malformed-payload tests
├── schemas/                   # telemetry.proto and telemetry.fbs
├── src/
│   ├── telemetry/             # Shared C++ model, synthetic generator, and traversal helpers
│   └── serialization/         # Protobuf and FlatBuffers encoders/decoders
├── benchmarks/                # Google Benchmark suites (encode, partial/full/verified read)
├── scripts/
│   ├── setup_ubuntu.sh        # Prepares Ubuntu 24.04 and builds Protobuf 36.2 from source
│   ├── run_all.sh             # Build, checks, benchmarks, Valgrind, and perf/strace entry point
│   └── plot_results.py        # Regenerates results/*.png from saved JSON and allocation logs
└── results/                   # Committed benchmark JSON, perf/Massif/Valgrind logs, and PNG charts
```

</details>

## License

MIT License. See [LICENSE](LICENSE).
