#ifndef WORKLOADS_H
#define WORKLOADS_H

#include <benchmark/benchmark.h>

// Applies the standard workload sizes to a benchmark.
// Each argument pair sets the metric count and the log count.
inline void workloads(benchmark::Benchmark* benchmark)
{
    benchmark->Args({1, 0})->Args({10, 10})->Args({100, 500})->Args({1000, 5000});
}

#endif
