#!/bin/sh

set -e

cd "$(dirname "$0")/.."

JOBS=${JOBS:-1}
REPS=${REPS:-5}

STAMP=$(date +%Y%m%d-%H%M%S)
mkdir -p results

need() {
    command -v "$1" > /dev/null || { echo "$1 not found. On Ubuntu, run scripts/setup_ubuntu.sh."; exit 1; }
}

build() {
    echo "== Building (Release, $JOBS job(s)) =="
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null
    cmake --build build --parallel "$JOBS"
}

run_checks() {
    echo "== Correctness checks =="
    ./build/telemetry_benchmark
    echo "Correctness checks passed"
}

run_benchmarks() {
    echo "== Benchmarks ($REPS repetition(s)) =="
    {
        date
        uname -a
        cc --version 2>/dev/null | head -1
        protoc --version 2>/dev/null || true
        grep -m1 "model name" /proc/cpuinfo 2>/dev/null || \
            sysctl -n machdep.cpu.brand_string 2>/dev/null || true
    } > "results/env-$STAMP.txt"
    ./build/telemetry_benchmarks \
        --benchmark_repetitions="$REPS" \
        --benchmark_format=json \
        --benchmark_out="results/benchmarks-$STAMP.json" \
        > /dev/null
    echo "Saved results/benchmarks-$STAMP.json and results/env-$STAMP.txt"
}

run_valgrind() {
    need valgrind
    echo "== Valgrind memcheck (separate Debug build) =="
    cmake -S . -B build-valgrind -DCMAKE_BUILD_TYPE=Debug > /dev/null
    cmake --build build-valgrind --parallel "$JOBS" > /dev/null
    valgrind --leak-check=full --error-exitcode=1 \
        ./build-valgrind/telemetry_benchmark > "results/valgrind-$STAMP.log" 2>&1
    tail -4 "results/valgrind-$STAMP.log"
}

run_massif() {
    echo "== Massif heap profiles (encode, all workloads) =="
    # Only encode cases. A read case's heap peak occurs while setup encodes its input, not in the read.
    for size in 1/0 10/10 100/500 1000/5000
    do
        for bench in BM_EncodeProtobuf BM_EncodeFlatBuffers
        do
            name="$bench-$(echo "$size" | tr / -)"
            echo "Profiling $name"
            # Google Benchmark re-executes itself to disable ASLR. Follow it, or Massif writes no profile.
            valgrind --tool=massif --trace-children=yes \
                --massif-out-file="results/massif-$name-$STAMP.out" \
                ./build-valgrind/telemetry_benchmarks \
                --benchmark_filter="^$bench/$size\$" --benchmark_min_time=0.01s \
                > /dev/null
            ms_print "results/massif-$name-$STAMP.out" \
                > "results/massif-$name-$STAMP.txt"
        done
    done
}

count_mallocs() {
    sudo perf stat -x, -e probe_libc:malloc -- \
        ./build/telemetry_benchmarks --benchmark_filter="^$1\$" --benchmark_min_time="$2x" \
        2>&1 > /dev/null | awk -F, '/probe_libc:malloc/{print $1}'
}

allocs_per_op() {
    setup_plus_1=$(count_mallocs "$1" 1)
    setup_plus_101=$(count_mallocs "$1" 101)
    awk -v a="$setup_plus_1" -v b="$setup_plus_101" 'BEGIN { printf "%.1f", (b - a) / 100 }'
}

run_profile() {
    need perf
    need strace
    echo "== CPU profiles, Large workload (separate build, timings not published) =="
    cmake -S . -B build-prof -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_CXX_FLAGS="-g -fno-omit-frame-pointer" > /dev/null
    cmake --build build-prof --parallel "$JOBS" > /dev/null
    for bench in BM_EncodeProtobuf BM_EncodeProtobufArena BM_ParseAndReadFullProtobuf BM_VerifyAndReadFullFlatBuffers
    do
        echo "Profiling $bench/1000/5000"
        perf record -q -F 999 --call-graph dwarf -o build-prof/perf.data -- \
            ./build-prof/telemetry_benchmarks --benchmark_filter="^$bench/1000/5000\$" \
            --benchmark_min_time=5s > /dev/null
        perf report -i build-prof/perf.data --no-children --stdio --percent-limit 2 \
            > "results/perf-$bench-$STAMP.txt" 2> /dev/null
    done

    echo "== Heap allocations per operation, Medium and Large =="
    libc=$(ldd build/telemetry_benchmarks | awk '/libc.so/{print $3}')
    sudo perf probe -q -d probe_libc:malloc 2> /dev/null || true
    sudo perf probe -q -x "$libc" malloc
    out="results/allocs-per-op-$STAMP.txt"
    echo "case allocations_per_op" > "$out"
    for bench in $(./build/telemetry_benchmarks --benchmark_list_tests | grep -E '/(100/500|1000/5000)$')
    do
        echo "$bench $(allocs_per_op "$bench")" >> "$out"
    done
    sudo perf probe -q -d probe_libc:malloc
    cat "$out"

    echo "== mmap, munmap and brk calls, Large FlatBuffers encode, 1000 iterations =="
    for bench in BM_EncodeFlatBuffers BM_EncodeFlatBuffersPresized
    do
        strace -f -c -e trace=mmap,munmap,brk -o "results/strace-$bench-1000-5000-$STAMP.txt" \
            ./build/telemetry_benchmarks --benchmark_filter="^$bench/1000/5000\$" \
            --benchmark_min_time=1000x > /dev/null
    done
}

if [ $# -gt 0 ]
then
    for arg in "$@"
    do
        case $arg in
            checks) build; run_checks ;;
            benchmarks) build; run_benchmarks ;;
            valgrind) run_valgrind ;;
            massif) run_valgrind; run_massif ;;
            profile) build; run_profile ;;
            *) echo "Unknown option: $arg"; exit 1 ;;
        esac
    done
else
    build
    run_checks
    run_benchmarks
    if command -v valgrind > /dev/null
    then
        run_valgrind
    else
        echo "Skipping Valgrind memcheck: valgrind not installed"
    fi
fi

echo "Done. Output in results/ (stamp $STAMP)."
