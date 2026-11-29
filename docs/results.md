# Full results

Full benchmark tables, CPU profiles, allocator experiments, and reproduction commands for the Protobuf vs. FlatBuffers telemetry benchmark (for a high-level summary, see the [README](../README.md)). Commands below run from the repository root.

This report compares [Protocol Buffers](https://protobuf.dev/) and [FlatBuffers](https://flatbuffers.dev/) on one synthetic telemetry data model across four batch sizes (Tiny through Large). It measures encode time, read time (partial, full, and verified), serialized payload size, heap allocations per operation, CPU profiles, and peak encode heap.

All headline timings come from one AWS EC2 `c7g.xlarge` instance (Graviton3, 4 Neoverse-V1 cores, one thread per core) running Ubuntu 24.04 (glibc 2.39) and GCC 13.3. Protobuf 36.2 was built from source in Release mode, and the benchmark itself uses a Release build (`-O3 -DNDEBUG`). The benchmark process was pinned to one core with `taskset`. Google Benchmark v1.9.5 disabled address-space layout randomization (ASLR) and ran 5 repetitions per case. Every table reports the median CPU time. Run-to-run variation (coefficient of variation) is 1.09% or less across all 44 cases. Two full runs from builds differing only in the FlatBuffers encoder differ by up to 4.3% on unchanged cases, so treat smaller differences as noise.

## Results

Raw benchmark JSON is in [`results/benchmarks-20261128-043626.json`](../results/benchmarks-20261128-043626.json). CPU topology is in [`results/lscpu.txt`](../results/lscpu.txt).

### Workloads

| Name | Metrics | Logs |
| :--- | ---: | ---: |
| Tiny | 1 | 0 |
| Small | 10 | 10 |
| Medium | 100 | 500 |
| Large | 1,000 | 5,000 |

### Encode latency and payload size

| Workload | Protobuf | Protobuf (arena) | FlatBuffers | FlatBuffers (presized) | Protobuf bytes | FlatBuffers bytes |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| Tiny | 0.284 µs | 0.285 µs | 0.258 µs | 0.292 µs | 63 | 192 |
| Small | 3.81 µs | 2.21 µs | 2.66 µs | 2.60 µs | 958 | 2,072 |
| Medium | 139.9 µs | 53.5 µs | 68.1 µs | 64.8 µs | 29,998 | 59,352 |
| Large | 1,520 µs | 650.5 µs | 1,170 µs | 660.2 µs | 305,798 | 624,152 |

FlatBuffers encodes ~1.1 to 2.1× faster than default Protobuf. With arena allocation, Protobuf encodes ~1.2 to 1.3× faster than FlatBuffers at Small and Medium. At Large, a presized FlatBuffers builder ties the arena (660.2 µs vs. 650.5 µs). Protobuf payloads are roughly half the size of FlatBuffers payloads (and one third at Tiny). Protobuf packs variable-length integers without padding, whereas FlatBuffers stores fixed-size aligned fields plus offset tables for in-place reads.

### Why default FlatBuffers slows down at Large (glibc allocator effect)

The default FlatBuffers Large encode time depends on glibc's allocator state. The default builder grows its buffer through several reallocations to hold ~600 KB and frees it at the end of each encode. It took 1.17 ms in the full run above and 1.31 ms when run alone. On November 3 (before the encoder fix), the full run took 0.79 ms (`results/large-encode-allocator-20261103.txt`).

In the slow state, each encode makes ~6 `brk` system calls (`results/strace-BM_EncodeFlatBuffers-1000-5000-20261128-043626.txt`) and 412 page faults. That spends 1.67 million CPU cycles in the kernel (~0.64 ms at Graviton3's 2.6 GHz). glibc returns the freed buffer to the kernel after every encode and faults fresh pages back in on the next one. Setting both `glibc.malloc.mmap_threshold` and `glibc.malloc.trim_threshold` high removes the effect (0.68 ms). Setting only one turns off glibc's dynamic thresholds. That leaves the default builder slow and slows the presized builder to 0.85 or 1.42 ms. Under glibc defaults, the presized builder stays at 0.66 ms in every run with zero page faults (`results/large-encode-allocator-20261128.txt`).

### Partial read

A partial read accesses only the batch ID and the first metric value.

| Workload | Protobuf (parse + partial) | Protobuf (arena) | FlatBuffers (partial) |
| :--- | ---: | ---: | ---: |
| Tiny | 0.323 µs | 0.320 µs | 3.54 ns |
| Small | 5.15 µs | 3.30 µs | 3.53 ns |
| Medium | 179.6 µs | 77.1 µs | 3.55 ns |
| Large | 2,084 µs | 1,008 µs | 3.56 ns |

FlatBuffers stays near 3.5 ns across all four workloads because it reads the buffer in place. Protobuf's partial read costs 84 to 95% of its full read, with or without an arena, because it needs to parse the entire message before reading any field.

### Full read (trusted vs. untrusted input)

A full read traverses every field, including string contents and nested attributes. The verify + full read column runs FlatBuffers buffer verification on every iteration. A server needs that check for untrusted network input.

| Workload | Protobuf (parse + full) | Protobuf (arena) | FlatBuffers (full) | FlatBuffers (verify + full) |
| :--- | ---: | ---: | ---: | ---: |
| Tiny | 0.362 µs | 0.352 µs | 32.4 ns | 70.9 ns |
| Small | 5.53 µs | 3.70 µs | 462 ns | 891 ns |
| Medium | 194.5 µs | 91.6 µs | 15.1 µs | 26.6 µs |
| Large | 2,189 µs | 1,115 µs | 155.2 µs | 271.8 µs |

For trusted input, FlatBuffers full reads are ~6 to 11× faster than arena Protobuf and ~11 to 14× faster than default Protobuf. For an untrusted network payload, verifying the buffer multiplies FlatBuffers read time by 1.75 to 2.2×. Even with verification, a verified full read is still ~3.4 to 5× faster than arena Protobuf and ~5 to 8× faster than default Protobuf. At Large, the verifier takes 42.5% of CPU samples and reading the fields takes 57%. The verifier costs nearly as much as the read because it checks every offset and length the reader later follows.

### Heap allocations per operation

Counts are deterministic across iterations. FlatBuffers reads allocate nothing. Protobuf allocates identically for both partial and full reads because both parse the whole message. Raw logs are in `results/allocs-per-op-20261128-043626.txt` (post-fix) and `results/allocs-per-op-20261128-040708.txt` (pre-fix).

| Case | Medium | Large |
| :--- | ---: | ---: |
| Encode Protobuf | 3,017 | 34,024 |
| Encode Protobuf (arena) | 14 | 4,055 |
| Encode FlatBuffers | 16 | 21 |
| Encode FlatBuffers (presized) | 6 | 6 |
| Parse + read Protobuf | 3,016 | 34,023 |
| Parse + read Protobuf (arena) | 13 | 4,054 |
| Read FlatBuffers (partial, full, verify + full) | 0 | 0 |

![Large-batch latency and heap allocations](../results/summary.png)

Left panel: median CPU time on Large (1,000 metrics, 5,000 logs). Right panel: deterministic heap allocation count per Large operation. Blue and teal bars are FlatBuffers. Gray bars are Protobuf.

### Where the CPU time goes (`perf` profiles)

Linux `perf` sampled four Large cases at 999 Hz with DWARF call stacks. The report lists only symbols accounting for at least 2% of samples, so each share is a lower bound.

| Case | Largest shares of samples | Profile |
| :--- | :--- | :--- |
| Encode Protobuf | glibc `malloc` and `free` 60%, string copies 5%, UTF-8 validation 4% | `results/perf-BM_EncodeProtobuf-20261128-043626.txt` |
| Encode Protobuf (arena) | glibc `malloc` and `free` 16%, arena allocation 10%, string copies 11%, UTF-8 validation 11% | `results/perf-BM_EncodeProtobufArena-20261128-043626.txt` |
| Parse + full read Protobuf | glibc `malloc` and `free` 48%, parser and object creation 25%, UTF-8 validation 6%, reading fields 4.5% | `results/perf-BM_ParseAndReadFullProtobuf-20261128-043626.txt` |
| Verify + full read FlatBuffers | reading fields 57%, verifier 42.5% | `results/perf-BM_VerifyAndReadFullFlatBuffers-20261128-043626.txt` |

### FlatBuffers encoder fix (profiling win)

Initial allocation profiling revealed 6,005 heap allocations per Large FlatBuffers encode. FlatBuffers itself needs only a handful. The benchmark encoder was constructing a fresh `std::vector` of attribute offsets for every metric and log. Reusing one cleared vector dropped presized allocations from 6,005 to 6. That cut encode time by 8 to 15% across Small, Medium, and Large with byte-identical output. Pre-fix timings are in `results/benchmarks-20261128-035300.json`.

| Workload | FlatBuffers before | after | FlatBuffers (presized) before | after |
| :--- | ---: | ---: | ---: | ---: |
| Tiny | 0.260 µs | 0.258 µs | 0.292 µs | 0.292 µs |
| Small | 2.96 µs | 2.66 µs | 2.93 µs | 2.60 µs |
| Medium | 79.5 µs | 68.1 µs | 76.4 µs | 64.8 µs |
| Large | 1,275 µs | 1,170 µs | 765.5 µs | 660.2 µs |

![Payload size ratio and FlatBuffers encoder fix speedup](../results/payload_and_fix.png)

Left panel: serialized FlatBuffers-to-Protobuf byte ratio across workloads. Right panel: percentage reduction in FlatBuffers encode latency after reusing one attribute offset vector.

### Peak encode heap (Valgrind Massif)

Valgrind Massif profiled both default encoders across all four workloads on November 3 (Debug build, prior to the encoder fix). Values are peak heap in KiB, including allocator overhead, the generated input batch, and the benchmark harness (`results/massif-*.txt`). Tiny and Small show identical peaks because the 102.4 KiB fixed baseline exceeds encoder usage.

| Case | Tiny (KiB) | Small (KiB) | Medium (KiB) | Large (KiB) |
| :--- | ---: | ---: | ---: | ---: |
| Encode Protobuf | 102.4 | 102.4 | 379.4 | 3,357.4 |
| Encode FlatBuffers | 102.4 | 102.4 | 374.9 | 2,978.2 |

## What this does and does not show

- Inputs use short strings and small integers. Real production telemetry with longer strings or sparser fields would shift wire sizes and ratios.
- All numbers reflect glibc 2.39 on Graviton3 (ARM64) compiled with GCC 13.3. A different allocator (such as jemalloc or mimalloc) would impact default Protobuf most and alter the Large FlatBuffers glibc trim effect.
- Timings measure single-threaded per-operation CPU cost with warm caches, not multi-threaded service request latency.
- Peak encode heap profiles (Massif) and Valgrind memcheck logs were captured before the FlatBuffers encoder vector-reuse fix. Peak read bytes were not measured separately from allocation counts.

## Method details

### Correctness and verification

`main.cpp` verifies field-by-field round-trip equality for all four workloads plus empty, metrics-only, and logs-only batches. It confirms arena and default Protobuf encodes produce identical bytes and asserts that four malformed payloads are rejected by the Protobuf parser or FlatBuffers verifier. Valgrind memcheck reported 0 errors and 0 leaks (`results/valgrind-20261128-040012.log`).

### Measurement protocol

- Input batches are generated once before the timed loop. Iterations therefore measure warm-cache performance.
- Encode benchmarks time full serialization, allocation, and teardown (including copying the finished FlatBuffers buffer into the returned `std::string`).
- Protobuf read benchmarks parse a fresh message on each iteration. Arena cases construct and destroy a `google::protobuf::Arena` per iteration for both encode and read.
- FlatBuffers trusted read cases verify the buffer once before the timed loop. `verify + full` verifies on every iteration.
- Full reads sum all numeric values and string bytes to prevent dead-code elimination. Each read case performs one untimed warmup read before timing begins.

### Profiling protocol

- `perf` profiles use a separate `build-prof` Release build with `-g -fno-omit-frame-pointer` (5 s per case at 999 Hz, DWARF call stacks). Profiled build timings are not published.
- Allocation counts attach a `perf` probe to glibc's `malloc`. Each case runs 1 iteration and 101 iterations, and `(count_101 - count_1) / 100` gives the per-operation count with setup canceled out.
- `strace -c` counts `mmap`, `munmap`, and `brk` syscalls over 1,000 Large FlatBuffers encodes.

### Pinned dependencies

| Dependency | Version | Role |
| :--- | :--- | :--- |
| Protobuf | 36.2 (Ubuntu setup script) / installed package | First serialization format |
| FlatBuffers | v25.12.19 (FetchContent) | Second serialization format |
| Google Benchmark | v1.9.5 (FetchContent) | Microbenchmark harness |

## Reproduce

Requires CMake 3.28+, Git, a C++20 compiler, and `protoc`.

- **macOS:** `brew install cmake git protobuf`
- **Ubuntu 24.04:** `sh scripts/setup_ubuntu.sh` (installs build and profiling tools and builds Protobuf 36.2 from source)

```bash
# Build Release and run correctness checks
sh scripts/run_all.sh checks

# Run all 44 benchmark cases (pin to one core on Linux)
taskset -c 3 sh scripts/run_all.sh benchmarks

# Linux-only profiling & memory checks
sh scripts/run_all.sh valgrind
sh scripts/run_all.sh massif
taskset -c 3 sh scripts/run_all.sh profile   # uses sudo for perf probes

# Regenerate charts from saved JSON/allocation files (requires matplotlib)
python3 scripts/plot_results.py
```

Direct executable paths after `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel`:
- `./build/telemetry_benchmark`: correctness checks
- `./build/telemetry_benchmarks`: Google Benchmark suite
