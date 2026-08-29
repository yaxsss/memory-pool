// Google Benchmark：对比 FixedSizePool 与默认 operator new/delete 的吞吐。
// 编译前提：find_package(benchmark) 成功（CMake 会自动跳过若未安装）。
#include "memory_pool.h"

#include <benchmark/benchmark.h>
#include <memory>

static void BM_DefaultAllocFree(benchmark::State& state) {
    for (auto _ : state) {
        void* p = operator new(state.range(0));
        benchmark::DoNotOptimize(p);
        operator delete(p);
    }
}
BENCHMARK(BM_DefaultAllocFree)->Range(16, 256);

static void BM_PoolAllocFree(benchmark::State& state) {
    hmp::FixedSizePool pool(state.range(0));
    for (auto _ : state) {
        void* p = pool.allocate();
        benchmark::DoNotOptimize(p);
        pool.deallocate(p);
    }
}
BENCHMARK(BM_PoolAllocFree)->Range(16, 256);

BENCHMARK_MAIN();
