#ifndef WORKLOADS_H
#define WORKLOADS_H

#include <benchmark/benchmark.h>

inline void workloads(benchmark::Benchmark* benchmark)
{
    benchmark->Args({1, 0})->Args({10, 10})->Args({100, 500})->Args({1000, 5000});
}

#endif
