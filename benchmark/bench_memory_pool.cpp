// Google Benchmark：对比 FixedSizePool 与默认 operator new/delete 的吞吐。
// 编译前提：find_package(benchmark) 成功（CMake 会自动跳过若未安装）。
#include "memory_pool.h"

#include <benchmark/benchmark.h>
#include <cstdint>
#include <list>
#include <memory>
#include <vector>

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

// 每线程同时持有多张 list（节点一直占着）；热路径对每张 list 做 push_back + pop_front。
// 128 B 块覆盖 list 节点。v1/v2 多线程仍共享同一把池。
namespace list_bench {

constexpr std::size_t kListBlock    = 128;
constexpr int         kNodesPerList = 32;
constexpr int         kMtLists      = 8;

template<class List>
void fill_n(List& xs, int n) {
    for (int i = 0; i < n; ++i) {
        xs.push_back(i);
    }
}

template<class List>
void churn_all(std::vector<List>& lists) {
    for (auto& xs : lists) {
        xs.push_back(0);
        benchmark::DoNotOptimize(xs.front());
        xs.pop_front();
    }
}

// 所有 list 拷贝同一份 Alloc（里面是同一个 pool*），不是每张 list 一把池。
template<class List>
std::vector<List> make_live_lists(int nlists, int nodes) {
    std::vector<List> lists;
    lists.reserve(static_cast<std::size_t>(nlists));
    for (int i = 0; i < nlists; ++i) {
        lists.emplace_back();
        fill_n(lists.back(), nodes);
    }
    return lists;
}

template<class List, class Alloc>
std::vector<List> make_live_lists(int nlists, int nodes, Alloc alloc) {
    std::vector<List> lists;
    lists.reserve(static_cast<std::size_t>(nlists));
    for (int i = 0; i < nlists; ++i) {
        lists.emplace_back(alloc);
        fill_n(lists.back(), nodes);
    }
    return lists;
}

hmp::FixedSizePool& shared_v1() {
    static hmp::FixedSizePool pool(kListBlock);
    return pool;
}

hmp::ThreadCachePool& shared_v2() {
    static hmp::ThreadCachePool pool(kListBlock);
    return pool;
}

} // namespace list_bench

static void BM_List_StdAlloc(benchmark::State& state) {
    const int nlists = static_cast<int>(state.range(0));
    auto lists = list_bench::make_live_lists<std::list<int>>(nlists, list_bench::kNodesPerList);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(nlists));
}
BENCHMARK(BM_List_StdAlloc)->Arg(4)->Arg(8)->Arg(16);

static void BM_List_V1Alloc(benchmark::State& state) {
    const int          nlists = static_cast<int>(state.range(0));
    hmp::FixedSizePool pool(list_bench::kListBlock);
    using Alloc = hmp::PoolAllocator<int, hmp::FixedSizePool>;
    Alloc alloc(pool);
    auto  lists = list_bench::make_live_lists<std::list<int, Alloc>>(
        nlists, list_bench::kNodesPerList, alloc);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(nlists));
}
BENCHMARK(BM_List_V1Alloc)->Arg(4)->Arg(8)->Arg(16);

static void BM_List_V2Alloc(benchmark::State& state) {
    const int nlists = static_cast<int>(state.range(0));
    // 单线程、多张 list，共用这一把 ThreadCachePool。
    hmp::ThreadCachePool pool(list_bench::kListBlock);
    using Alloc = hmp::PoolAllocator<int, hmp::ThreadCachePool>;
    Alloc alloc(pool);
    auto  lists = list_bench::make_live_lists<std::list<int, Alloc>>(
        nlists, list_bench::kNodesPerList, alloc);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(nlists));
}
BENCHMARK(BM_List_V2Alloc)->Arg(4)->Arg(8)->Arg(16);

static void BM_List_StdAlloc_MT(benchmark::State& state) {
    auto lists = list_bench::make_live_lists<std::list<int>>(list_bench::kMtLists,
                                                             list_bench::kNodesPerList);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(list_bench::kMtLists));
}
BENCHMARK(BM_List_StdAlloc_MT)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

static void BM_List_V1Alloc_MT(benchmark::State& state) {
    using Alloc = hmp::PoolAllocator<int, hmp::FixedSizePool>;
    Alloc alloc(list_bench::shared_v1());
    auto  lists = list_bench::make_live_lists<std::list<int, Alloc>>(
        list_bench::kMtLists, list_bench::kNodesPerList, alloc);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(list_bench::kMtLists));
}
BENCHMARK(BM_List_V1Alloc_MT)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

static void BM_List_V2Alloc_MT(benchmark::State& state) {
    using Alloc = hmp::PoolAllocator<int, hmp::ThreadCachePool>;
    Alloc alloc(list_bench::shared_v2());
    auto  lists = list_bench::make_live_lists<std::list<int, Alloc>>(
        list_bench::kMtLists, list_bench::kNodesPerList, alloc);
    for (auto _ : state) {
        list_bench::churn_all(lists);
    }
    state.SetItemsProcessed(state.iterations() * static_cast<std::int64_t>(list_bench::kMtLists));
}
BENCHMARK(BM_List_V2Alloc_MT)->Threads(1)->Threads(2)->Threads(4)->Threads(8)->UseRealTime();

BENCHMARK_MAIN();
