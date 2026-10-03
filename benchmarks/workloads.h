#pragma once

#include <benchmark/benchmark.h>

// Register four workloads: tiny, small, medium, and large.
// Arguments: {metric count, log count}.
inline void workloads(benchmark::Benchmark *benchmark)
{
    benchmark
        ->Args({1, 0})
        ->Args({10, 10})
        ->Args({100, 500})
        ->Args({1000, 5000});
}