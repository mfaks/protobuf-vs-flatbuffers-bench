#!/bin/sh

# Build, check, and benchmark the two serialization formats.

# Stop the script on the first error.
set -e

# Run from the repository root. The paths below are relative to this directory.
cd "$(dirname "$0")/.."

JOBS=${JOBS:-1}
REPS=${REPS:-5}
PORT=${PORT:-8091}

# Use one time stamp for the whole run. Each output file name contains this stamp.
STAMP=$(date +%Y%m%d-%H%M%S)
mkdir -p results

# Build the Release targets into the build directory.
build() {
    echo "== Building (Release, $JOBS job(s)) =="
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release > /dev/null
    cmake --build build --parallel "$JOBS"
}

run_checks() {
    echo "== Correctness checks =="
    ./build/telemetry_benchmark > /dev/null
    echo "Correctness checks passed"

    ./build/telemetry_server "$PORT" 127.0.0.1 > /dev/null 2>&1 &
    SERVER=$!
    # The trap stops the server if the script exits early.
    trap 'kill $SERVER 2>/dev/null' EXIT
    sleep 1
    if ./build/telemetry_client "http://127.0.0.1:$PORT" > "results/client-$STAMP.log"
    then
        tail -1 "results/client-$STAMP.log"
    else
        cat "results/client-$STAMP.log"
        exit 1
    fi
    kill $SERVER
    trap - EXIT
}

run_benchmarks() {
    echo "== Benchmarks ($REPS repetition(s)) =="
    # Save the host environment with the results so later runs are comparable.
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

# Use a separate Debug build so the Release build stays unchanged.
run_valgrind() {
    echo "== Valgrind memcheck (separate Debug build) =="
    cmake -S . -B build-valgrind -DCMAKE_BUILD_TYPE=Debug > /dev/null
    cmake --build build-valgrind --parallel "$JOBS" > /dev/null
    valgrind --leak-check=full --error-exitcode=1 \
        ./build-valgrind/telemetry_benchmark > "results/valgrind-$STAMP.log" 2>&1
    tail -4 "results/valgrind-$STAMP.log"
}

# This step uses the build-valgrind directory from run_valgrind.
run_massif() {
    echo "== Massif heap profiles (all workloads) =="
    for size in 1/0 10/10 100/500 1000/5000
    do
        for bench in BM_EncodeProtobuf BM_EncodeFlatBuffers \
                     BM_ParseAndReadFullProtobuf BM_ReadFullFlatBuffers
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

if [ $# -gt 0 ]
then
    for arg in "$@"
    do
        case $arg in
            checks) build; run_checks ;;
            benchmarks) build; run_benchmarks ;;
            valgrind) run_valgrind ;;
            # The massif step needs the Debug build from the valgrind step.
            massif) run_valgrind; run_massif ;;
            *) echo "Unknown option: $arg"; exit 1 ;;
        esac
    done
else
    build
    run_checks
    run_benchmarks
    run_valgrind
fi

echo "Done. Output in results/ (stamp $STAMP)."