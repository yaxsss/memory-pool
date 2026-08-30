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
BENCHMARK(BM_DefaultAllocFree)->RangeMultiplier(2)->Range(16, 256);

static void BM_PoolAllocFree(benchmark::State& state) {
    hmp::FixedSizePool pool(state.range(0));
    for (auto _ : state) {
        void* p = pool.allocate();
        benchmark::DoNotOptimize(p);
        pool.deallocate(p);
    }
}
BENCHMARK(BM_PoolAllocFree)->RangeMultiplier(2)->Range(16, 256);

static void BM_V2_AllocFree(benchmark::State& state) {
    hmp::ThreadCachePool pool(state.range(0));
    for (auto _ : state) {
        void* p = pool.allocate();
        benchmark::DoNotOptimize(p);
        pool.deallocate(p);
    }
}
BENCHMARK(BM_V2_AllocFree)->RangeMultiplier(2)->Range(16, 256);

namespace {

constexpr std::size_t kContendedBlock = 64;

hmp::FixedSizePool& shared_v1() {
    static hmp::FixedSizePool pool(kContendedBlock);
    return pool;
}

hmp::ThreadCachePool& shared_v2() {
    static hmp::ThreadCachePool pool(kContendedBlock);
    return pool;
}

void alloc_free_once(auto& pool) {
    void* p = pool.allocate();
    benchmark::DoNotOptimize(p);
    pool.deallocate(p);
}

} // namespace

static void BM_V1_ContendedAllocFree(benchmark::State& state) {
    auto& pool = shared_v1();
    for (auto _ : state) {
        alloc_free_once(pool);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_V1_ContendedAllocFree)
    ->Threads(1)
    ->Threads(2)
    ->Threads(4)
    ->Threads(8)
    ->UseRealTime()
    ->Unit(benchmark::kNanosecond);

static void BM_V2_ContendedAllocFree(benchmark::State& state) {
    auto& pool = shared_v2();
    for (auto _ : state) {
        alloc_free_once(pool);
    }
    state.SetItemsProcessed(state.iterations());
}
BENCHMARK(BM_V2_ContendedAllocFree)
    ->Threads(1)
    ->Threads(2)
    ->Threads(4)
    ->Threads(8)
    ->UseRealTime()
    ->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
