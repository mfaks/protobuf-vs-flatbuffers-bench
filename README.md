# Protobuf vs FlatBuffers Telemetry Benchmark

[Summary](#summary) • [Results](#results) • [Method](#method) • [Limitations](#limitations) • [Build](#build) • [Run](#run)

This project compares the speed and size of two data serialization formats created by Google, [Protocol Buffers](https://protobuf.dev/) and [FlatBuffers](https://flatbuffers.dev/), for one telemetry data model.

It measures how long it takes to encode and read a batch of telemetry, how large the payload is, and how many heap allocations each operation makes. Linux `perf` profiles show where the time goes.

## Summary

Each workload is one telemetry batch, from Tiny (1 metric, 0 logs) to Large (1,000 metrics and 5,000 logs). The [workload table](#workloads) lists all four.

- FlatBuffers encodes ~1.1 to 2.1× faster than default Protobuf. With arena allocation, Protobuf encodes ~1.2 to 1.3× faster than FlatBuffers at Small and Medium, FlatBuffers is faster at Tiny, and a presized FlatBuffers builder ties the arena at Large (660 µs vs 650 µs). The default builder is slower at Large because of the allocator effect below. Default Protobuf makes 34,024 heap allocations per Large encode, and at least 60% of its encode samples are in glibc `malloc` and `free`. An arena cuts that to 4,055 allocations and 16% of samples.
- The Protobuf payload is approximately half the size of the FlatBuffers payload, and about a third at Tiny, where FlatBuffers' fixed per-buffer overhead dominates. Protobuf stores integers as variable-length numbers without padding, while FlatBuffers stores fixed-size, aligned fields plus offset tables that make in-place reads possible.
- For trusted input, a full FlatBuffers read is ~6 to 11× faster than an arena Protobuf parse and full read, and ~11 to 14× faster than default Protobuf. Default Protobuf makes 34,023 heap allocations to parse a Large batch, and at least 48% of its parse and read samples are in `malloc` and `free`, while reading the fields takes 4.5%. FlatBuffers reads make no allocations. For untrusted input, verify + full read is ~3.4 to 5× faster than arena Protobuf and ~5 to 8× faster than default Protobuf. Use the untrusted-input arena ratio for a server that receives data from a network.
- A partial FlatBuffers read stays near 3.5 ns for all workloads because it reads the buffer in place. Protobuf's partial read costs 84 to 95% of its full read, with or without an arena, because it must parse the full message first.
- Profiling found an extra cost in this project's own FlatBuffers encoder. It built a temporary vector for the attributes of every metric and log, 6,005 heap allocations per Large encode with a presized builder. Reusing one vector cut that to 6 and made FlatBuffers encode 8 to 15% faster at Small, Medium, and Large, with byte-identical output.
- At Large, the default FlatBuffers encode takes 1.17 to 1.31 ms with glibc's default settings, and 0.68 ms when glibc is set to keep freed memory. In the slow state, glibc returns the builder's freed buffer to the kernel after every encode and faults it back in on the next one, 412 page faults per encode. A builder presized to the payload size never grows its buffer, has no page faults, and stays at 0.66 ms.
- Encode heap peaks are similar at Medium. At Large, FlatBuffers encode peaks ~11% lower. Both encoders request almost the same heap, and the difference is allocator overhead, which grows with the number of allocations. These heap profiles predate the encoder fix.
- The field-by-field checks pass for all workloads, including empty, metrics-only, and logs-only batches, and the checker rejects four malformed payloads. The arena encode produces the same bytes as the default encode. Valgrind memcheck ran the checks before the encoder fix and reported 0 errors and no leaks.

## Results

All results come from one AWS EC2 `c7g.xlarge` instance (Graviton3, 4 Neoverse-V1 cores, one thread per core) with Ubuntu 24.04 (glibc 2.39), GCC 13.3, Protobuf 36.2 built from source in Release mode by `scripts/setup_ubuntu.sh`, and a Release build (`-O3 -DNDEBUG`).
The benchmark process was pinned to one core with `taskset`, and Google Benchmark disabled address-space randomization (ASLR) for more repeatable timings.
Google Benchmark v1.9.5 ran 5 repetitions per case. The tables show the median CPU time. The run-to-run variation (coefficient of variation) is 1.09% or less for all 44 cases.
Two full runs from builds that differ only in the FlatBuffers encoder differ by up to 4.3% on cases whose code did not change, so treat smaller differences between cases as noise.
The raw data is in `results/benchmarks-20261128-043626.json`, and the CPU details are in `results/lscpu.txt`.

### Workloads

| Name | Metrics | Logs |
| --- | --- | --- |
| Tiny | 1 | 0 |
| Small | 10 | 10 |
| Medium | 100 | 500 |
| Large | 1,000 | 5,000 |

### Encode

| Workload | Protobuf | Protobuf (arena) | FlatBuffers | FlatBuffers (presized) | Protobuf bytes | FlatBuffers bytes |
| --- | --- | --- | --- | --- | --- | --- |
| Tiny | 0.284 µs | 0.285 µs | 0.258 µs | 0.292 µs | 63 | 192 |
| Small | 3.81 µs | 2.21 µs | 2.66 µs | 2.60 µs | 958 | 2,072 |
| Medium | 139.9 µs | 53.5 µs | 68.1 µs | 64.8 µs | 29,998 | 59,352 |
| Large | 1,520 µs | 650.5 µs | 1,170 µs | 660.2 µs | 305,798 | 624,152 |

The default FlatBuffers Large time depends on glibc's allocator state. The default builder grows its buffer through several reallocations to hold ~600 KB, and frees it at the end of each encode. Its Large encode took 1.17 ms in the full run above and 1.31 ms when run alone. On November 3, before the encoder fix, the full run took 0.79 ms (`results/large-encode-allocator-20261103.txt`).

In the slow state, each encode makes ~6 `brk` system calls (`results/strace-BM_EncodeFlatBuffers-1000-5000-20261128-043626.txt`) and 412 page faults, and spends 1.67 million CPU cycles in the kernel, about 0.64 ms at Graviton3's 2.6 GHz. glibc shrinks the heap when the buffer is freed and grows it again for the next encode, and the kernel faults in fresh pages each time. Setting both `glibc.malloc.mmap_threshold` and `glibc.malloc.trim_threshold` high removes the effect (0.68 ms). Setting only one of them leaves the default builder slow and slows the presized builder to 0.85 or 1.42 ms, because setting either one turns off glibc's dynamic thresholds. With glibc's defaults, the presized builder took 0.66 ms in every run, with no page faults. The measurements are in `results/large-encode-allocator-20261128.txt`.

### Partial read

A partial read reads the batch ID and the first metric value.

| Workload | Protobuf (parse + partial) | Protobuf (arena) | FlatBuffers (partial) |
| --- | --- | --- | --- |
| Tiny | 0.323 µs | 0.320 µs | 3.54 ns |
| Small | 5.15 µs | 3.30 µs | 3.53 ns |
| Medium | 179.6 µs | 77.1 µs | 3.55 ns |
| Large | 2,084 µs | 1,008 µs | 3.56 ns |

### Full read

A full read reads every field, including string contents and nested attributes.
The verify + full read column adds FlatBuffers verification in each iteration, which a server needs for untrusted input.

| Workload | Protobuf (parse + full) | Protobuf (arena) | FlatBuffers (full) | FlatBuffers (verify + full) |
| --- | --- | --- | --- | --- |
| Tiny | 0.362 µs | 0.352 µs | 32.4 ns | 70.9 ns |
| Small | 5.53 µs | 3.70 µs | 462 ns | 891 ns |
| Medium | 194.5 µs | 91.6 µs | 15.1 µs | 26.6 µs |
| Large | 2,189 µs | 1,115 µs | 155.2 µs | 271.8 µs |

Verification multiplies the FlatBuffers full-read time by 1.75 to 2.2×. At Large, the verifier takes 42.5% of the verify + full read samples and reading the fields takes 57%. The verifier costs almost as much as the read because it checks every offset and length that the read later follows.

### Heap allocations per operation

The counts are the same in every iteration. FlatBuffers reads allocate nothing. Protobuf allocates the same amount for a partial and a full read, because both parse the whole message.
The counts are in `results/allocs-per-op-20261128-043626.txt`, and the counts before the encoder fix are in `results/allocs-per-op-20261128-040708.txt`.

| Case | Medium | Large |
| --- | --- | --- |
| Encode Protobuf | 3,017 | 34,024 |
| Encode Protobuf (arena) | 14 | 4,055 |
| Encode FlatBuffers | 16 | 21 |
| Encode FlatBuffers (presized) | 6 | 6 |
| Parse + read Protobuf | 3,016 | 34,023 |
| Parse + read Protobuf (arena) | 13 | 4,054 |
| Read FlatBuffers (partial, full, verify + full) | 0 | 0 |

### Where the time goes

Linux `perf` sampled four Large cases, one for each explanation in the Summary. The report lists only symbols with at least 2% of the samples, so each share is a lower bound.

| Case | Largest shares of samples | Profile |
| --- | --- | --- |
| Encode Protobuf | glibc `malloc` and `free` 60%, string copies 5%, UTF-8 validation 4% | `results/perf-BM_EncodeProtobuf-20261128-043626.txt` |
| Encode Protobuf (arena) | glibc `malloc` and `free` 16%, arena allocation 10%, string copies 11%, UTF-8 validation 11% | `results/perf-BM_EncodeProtobufArena-20261128-043626.txt` |
| Parse + full read Protobuf | glibc `malloc` and `free` 48%, parser and object creation 25%, UTF-8 validation 6%, reading the fields 4.5% | `results/perf-BM_ParseAndReadFullProtobuf-20261128-043626.txt` |
| Verify + full read FlatBuffers | reading the fields 57%, verifier 42.5% | `results/perf-BM_VerifyAndReadFullFlatBuffers-20261128-043626.txt` |

### FlatBuffers encoder fix

The allocation counts showed 6,005 heap allocations per Large FlatBuffers encode, where FlatBuffers itself needs only a few. The encoder built a new `std::vector` of attribute offsets for every metric and log. It now reuses one cleared vector, and the encoded bytes are unchanged.

| Workload | FlatBuffers before | after | FlatBuffers (presized) before | after |
| --- | --- | --- | --- | --- |
| Tiny | 0.260 µs | 0.258 µs | 0.292 µs | 0.292 µs |
| Small | 2.96 µs | 2.66 µs | 2.93 µs | 2.60 µs |
| Medium | 79.5 µs | 68.1 µs | 76.4 µs | 64.8 µs |
| Large | 1,275 µs | 1,170 µs | 765.5 µs | 660.2 µs |

The before times are in `results/benchmarks-20261128-035300.json`. Tiny has one metric, so it does not change.

### Peak encode heap

Valgrind Massif profiled both default encoders at every workload on the same instance type on November 3, using a Debug build, before the encoder fix.
The table shows each profile's peak heap in KiB, including allocator overhead, the generated input batch, and the benchmark harness.
Both cases show the same peak at Tiny and Small because the fixed baseline (102.4 KiB) exceeds the encoder's own usage.
The full profiles are in `results/massif-*.txt`.

| Case | Tiny | Small | Medium | Large |
| --- | --- | --- | --- | --- |
| Encode Protobuf | 102.4 | 102.4 | 379.4 | 3,357.4 |
| Encode FlatBuffers | 102.4 | 102.4 | 374.9 | 2,978.2 |

## Method

The correctness checks also cover empty batches, batches with metrics only or logs only, and four malformed payloads that the Protobuf parser or the FlatBuffers verifier must reject. Valgrind memcheck ran these checks before the encoder fix, in `results/valgrind-20261128-040012.log`.

### Measurement

- The generator makes the input before the timed loop starts. All iterations use the same input and measure performance with warm caches.
- Encode benchmarks measure the full encode, the allocation, and the cleanup. A FlatBuffers encode also copies the completed buffer into the returned string.
- Protobuf read benchmarks parse a fresh message in each iteration. The arena cases create and destroy a Protobuf arena in each iteration, for both encode and read. FlatBuffers read benchmarks access the root and read fields in place. Protobuf parsing copies string data into the message, but neither read loop copies strings.
- FlatBuffers read benchmarks verify the buffer one time before the timed loop. They show the read cost for trusted input. The verify + full read benchmark verifies in each iteration. It shows the read cost for untrusted input.
- Full reads sum all numeric values and string bytes to touch every field.
- The script sets no warm-up time. Each read case does one untimed read before the timed loop starts.
- The payload size is the size of the serialized output.

### Profiling

- Profiles use a separate build with debug info and frame pointers (`build-prof`). `perf record` sampled each case at 999 Hz with DWARF call stacks for 5 seconds. The profiled build's timings are not published.
- Allocation counts come from a `perf` probe on glibc's `malloc`. Each case runs once with 1 iteration and once with 101 iterations, and the difference divided by 100 is the count per operation, so setup cancels out.
- `strace -c` counted the `mmap`, `munmap`, and `brk` calls of 1,000 Large FlatBuffers encodes.
- `sh scripts/run_all.sh profile` reruns all three.

## Limitations

- The data is synthetic, with short strings and small integers. Real data would change the sizes and ratios.
- All timings use glibc's allocator on one machine. Another allocator would change default Protobuf the most, because it allocates every message and string separately, and would change the Large FlatBuffers encode effect.
- The results are per-operation costs in one thread, not request latency.
- Read memory is counted as allocations per operation. Peak read bytes were not measured, and the peak encode heap profiles predate the encoder fix.
- The project was built with GCC 13 only.

## Future work

- Add a workload built from real telemetry with longer strings and realistic values.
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
| `schemas/` | Protobuf and FlatBuffers schemas |
| `scripts/setup_ubuntu.sh` | Prepares a fresh Ubuntu 24.04 machine and builds Protobuf 36.2 |
| `scripts/run_all.sh` | Build and measurement entry point |
| `results/` | Saved output files |

</details>

## Build

The build needs CMake 3.28 or newer, Git, a C++20 compiler, and an installed Protobuf package with `protoc`.
The first configuration needs network access to download the other dependencies at fixed versions.

On macOS, run `brew install cmake git protobuf`.
On Ubuntu 24.04, run `sh scripts/setup_ubuntu.sh`. It installs the build and profiling tools and builds Protobuf 36.2, the version used for the results, from source.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

## Run

```
sh scripts/run_all.sh
```

With no arguments, the script builds the project and runs `checks`, `benchmarks`, and `valgrind`. It skips `valgrind` when Valgrind is not installed.
Pass one or more subcommands to run only those steps:

- `sh scripts/run_all.sh checks` builds the project and runs the correctness checks.
- `sh scripts/run_all.sh benchmarks` builds the project, runs the 44 benchmark cases, and saves an environment record.
- `sh scripts/run_all.sh valgrind` makes a Debug build and runs Valgrind memcheck (Linux only).
- `sh scripts/run_all.sh massif` runs Valgrind memcheck and 8 Massif heap profiles, one for each encoder and workload (Linux only).
- `sh scripts/run_all.sh profile` makes a separate build with debug info and frame pointers. It saves `perf` profiles of four Large cases, heap allocations per operation for every Medium and Large case, and `mmap` counts for both Large FlatBuffers encoders (Linux only, uses `sudo`).

On Linux, pin the benchmarks to one core: `taskset -c 3 sh scripts/run_all.sh benchmarks profile`.

To run the executables directly, use:

- `./build/telemetry_benchmark` runs the correctness checks.
- `./build/telemetry_benchmarks` runs the Google Benchmark cases.

## Dependencies

<details>
<summary>Show the dependencies</summary>

| Dependency | Version | Purpose |
| --- | --- | --- |
| Protobuf | installed package | First serialization format |
| FlatBuffers | v25.12.19 | Second serialization format |
| Google Benchmark | v1.9.5 | Microbenchmark harness |

</details>
