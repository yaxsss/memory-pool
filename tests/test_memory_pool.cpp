#include "memory_pool.h"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <list>
#include <new>
#include <thread>
#include <unordered_set>
#include <vector>

TEST_CASE("FixedSizePool basic alloc/free", "[pool]") {
    hmp::FixedSizePool pool(32);
    void*              p1 = pool.allocate();
    void*              p2 = pool.allocate();
    REQUIRE(p1 != nullptr);
    REQUIRE(p2 != nullptr);
    REQUIRE(p1 != p2);
    pool.deallocate(p1);
    pool.deallocate(p2);
    REQUIRE(pool.stats().alloc_count == 2);
    REQUIRE(pool.stats().free_count == 2);
}

TEST_CASE("FixedSizePool stats peak_bytes and total_bytes_served", "[pool][stats]") {
    hmp::FixedSizePool pool(32);
    const auto         bs = pool.block_size();

    void* p1 = pool.allocate();
    void* p2 = pool.allocate();
    REQUIRE(pool.stats().current_bytes == bs * 2);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 2);

    pool.deallocate(p1);
    REQUIRE(pool.stats().current_bytes == bs);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 2);

    pool.deallocate(p2);
    REQUIRE(pool.stats().current_bytes == 0);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 2);

    void* p3 = pool.allocate();
    REQUIRE(pool.stats().current_bytes == bs);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 3);
    pool.deallocate(p3);
}

TEST_CASE("FixedSizePool alignment guarantee", "[pool][align]") {
    const std::size_t alignments[] = {8, 16, 32, 64};
    for (const auto alignment : alignments) {
        hmp::FixedSizePool pool(24, 8, alignment);
        REQUIRE(pool.alignment() >= alignment);
        REQUIRE(pool.block_size() % pool.alignment() == 0);

        std::vector<void*> ptrs;
        ptrs.reserve(16);
        for (int i = 0; i < 16; ++i) {
            void*      p    = pool.allocate();
            const auto addr = reinterpret_cast<std::uintptr_t>(p);
            REQUIRE(addr % alignment == 0);
            REQUIRE(addr % pool.alignment() == 0);
            ptrs.push_back(p);
        }
        for (void* p : ptrs) {
            pool.deallocate(p);
        }
    }
}

TEST_CASE("FixedSizePool rounds block_size up", "[pool][align]") {
    {
        hmp::FixedSizePool pool(1);
        REQUIRE(pool.block_size() >= sizeof(void*));
        REQUIRE(pool.block_size() % pool.alignment() == 0);
    }
    {
        hmp::FixedSizePool pool(40, 64, 64);
        REQUIRE(pool.block_size() == 64);
        REQUIRE(pool.block_size() % pool.alignment() == 0);
    }
    {
        hmp::FixedSizePool pool(64, 64, 64);
        REQUIRE(pool.block_size() == 64);
    }
    {
        hmp::FixedSizePool pool(65, 64, 64);
        REQUIRE(pool.block_size() == 128);
    }
}

TEST_CASE("ThreadCachePool basic alloc/free and user stats", "[tcache]") {
    hmp::ThreadCachePool pool(32, 64, alignof(std::max_align_t), 8);
    const auto           bs = pool.block_size();
    REQUIRE(pool.batch_size() == 8);

    void* p1 = pool.allocate();
    void* p2 = pool.allocate();
    REQUIRE(p1 != nullptr);
    REQUIRE(p2 != nullptr);
    REQUIRE(p1 != p2);
    REQUIRE(pool.stats().alloc_count == 2);
    REQUIRE(pool.stats().current_bytes == bs * 2);
    REQUIRE(pool.stats().cache_misses == 1);
    REQUIRE(pool.stats().cache_hits == 1);

    pool.deallocate(p1);
    pool.deallocate(p2);
    REQUIRE(pool.stats().free_count == 2);
    REQUIRE(pool.stats().current_bytes == 0);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 2);
}

TEST_CASE("ThreadCachePool alignment follows central heap", "[tcache][align]") {
    hmp::ThreadCachePool pool(40, 8, 64, 4);
    REQUIRE(pool.block_size() == 64);
    REQUIRE(pool.alignment() == 64);
    std::vector<void*> ptrs;
    for (int i = 0; i < 10; ++i) {
        void* p = pool.allocate();
        REQUIRE(reinterpret_cast<std::uintptr_t>(p) % 64 == 0);
        ptrs.push_back(p);
    }
    for (void* p : ptrs) {
        pool.deallocate(p);
    }
}

TEST_CASE("ThreadCachePool refills a batch when TLS is empty", "[tcache]") {
    const std::size_t batches[] = {16, 32};
    for (const auto batch : batches) {
        hmp::ThreadCachePool pool(32, 64, alignof(std::max_align_t), batch);
        std::vector<void*>   hold;
        hold.reserve(batch + 1);
        for (std::size_t i = 0; i < batch + 1; ++i) {
            hold.push_back(pool.allocate());
        }
        REQUIRE(pool.stats().cache_misses == 2);
        REQUIRE(pool.stats().cache_hits == batch - 1);
        REQUIRE(pool.stats().alloc_count == batch + 1);
        for (void* p : hold) {
            pool.deallocate(p);
        }
    }
}

TEST_CASE("ThreadCachePool spills a batch back to central on TLS overflow", "[tcache][thread]") {
    constexpr std::size_t kBatch = 8;
    hmp::ThreadCachePool  pool(32, 64, alignof(std::max_align_t), kBatch);
    const int             n = static_cast<int>(kBatch * 3);
    std::vector<void*>    ptrs;
    ptrs.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        ptrs.push_back(pool.allocate());
    }

    std::thread consumer([&] {
        for (void* p : ptrs) {
            pool.deallocate(p);
        }
        const auto hits_before = pool.stats().cache_hits;
        void*      p           = pool.allocate();
        REQUIRE(p != nullptr);
        REQUIRE(pool.stats().cache_hits == hits_before + 1);
        pool.deallocate(p);
    });
    consumer.join();

    REQUIRE(pool.stats().free_count == static_cast<std::size_t>(n) + 1);
    REQUIRE(pool.stats().current_bytes == 0);
}

TEST_CASE("ThreadCachePool concurrent alloc/free on N threads", "[tcache][thread]") {
    constexpr int        kThreads   = 8;
    constexpr int        kPerThread = 128;
    hmp::ThreadCachePool pool(64, 32, 64, 16);

    std::atomic<int>         failures{0};
    std::vector<std::thread> ts;
    ts.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        ts.emplace_back([&, t] {
            std::vector<void*> ptrs;
            ptrs.reserve(kPerThread);
            for (int i = 0; i < kPerThread; ++i) {
                void* p = pool.allocate();
                if (p == nullptr || (reinterpret_cast<std::uintptr_t>(p) % 64) != 0) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    return;
                }
                *static_cast<std::uint64_t*>(p) =
                    (static_cast<std::uint64_t>(t + 1) << 32) | static_cast<std::uint32_t>(i);
                ptrs.push_back(p);
            }
            auto sorted = ptrs;
            std::sort(sorted.begin(), sorted.end());
            if (std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end()) {
                failures.fetch_add(1, std::memory_order_relaxed);
            }
            for (int i = 0; i < kPerThread; ++i) {
                const auto expect =
                    (static_cast<std::uint64_t>(t + 1) << 32) | static_cast<std::uint32_t>(i);
                if (*static_cast<std::uint64_t*>(ptrs[i]) != expect) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                }
            }
            for (void* p : ptrs) {
                pool.deallocate(p);
            }
        });
    }
    for (auto& th : ts) {
        th.join();
    }

    REQUIRE(failures.load() == 0);
    REQUIRE(pool.stats().alloc_count == static_cast<std::size_t>(kThreads * kPerThread));
    REQUIRE(pool.stats().free_count == static_cast<std::size_t>(kThreads * kPerThread));
    REQUIRE(pool.stats().current_bytes == 0);
}

TEST_CASE("ThreadCachePool unique pointers then cross-thread free", "[tcache][thread]") {
    constexpr int        kThreads   = 4;
    constexpr int        kPerThread = 64;
    hmp::ThreadCachePool pool(32, 64, alignof(std::max_align_t), 16);

    std::vector<std::vector<void*>> held(kThreads);
    std::vector<std::thread>        ts;
    ts.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        ts.emplace_back([&, t] {
            held[t].reserve(kPerThread);
            for (int i = 0; i < kPerThread; ++i) {
                held[t].push_back(pool.allocate());
            }
        });
    }
    for (auto& th : ts) {
        th.join();
    }

    std::unordered_set<void*> all;
    all.reserve(static_cast<std::size_t>(kThreads * kPerThread));
    for (const auto& vec : held) {
        for (void* p : vec) {
            REQUIRE(p != nullptr);
            REQUIRE(all.insert(p).second);
        }
    }
    REQUIRE(all.size() == static_cast<std::size_t>(kThreads * kPerThread));
    REQUIRE(pool.stats().current_bytes == pool.block_size() * all.size());

    for (const auto& vec : held) {
        for (void* p : vec) {
            pool.deallocate(p);
        }
    }
    REQUIRE(pool.stats().free_count == all.size());
    REQUIRE(pool.stats().current_bytes == 0);
}

namespace {

struct Tracer {
    static int lives;
    int        value;
    explicit Tracer(int v) : value(v) {
        ++lives;
    }
    ~Tracer() {
        --lives;
    }
};

int Tracer::lives = 0;

} // namespace

TEST_CASE("FixedSizePool make_unique constructs and deletes via pool", "[pool][stl]") {
    Tracer::lives = 0;
    hmp::FixedSizePool pool(64);
    {
        auto p = pool.make_unique<Tracer>(7);
        REQUIRE(p->value == 7);
        REQUIRE(Tracer::lives == 1);
        REQUIRE(pool.stats().alloc_count == 1);
        REQUIRE(pool.stats().current_bytes == pool.block_size());
    }
    REQUIRE(Tracer::lives == 0);
    REQUIRE(pool.stats().free_count == 1);
    REQUIRE(pool.stats().current_bytes == 0);
}

TEST_CASE("ThreadCachePool make_unique rejects oversized T", "[tcache][stl]") {
    hmp::ThreadCachePool pool(32);
    struct Big {
        char buf[512];
    };
    REQUIRE_THROWS_AS(pool.make_unique<Big>(), std::bad_alloc);
    REQUIRE(pool.stats().alloc_count == 0);
}

TEST_CASE("PoolAllocator works with std::list", "[pool][stl]") {
    hmp::FixedSizePool pool(128);
    using Alloc = hmp::PoolAllocator<int, hmp::FixedSizePool>;
    std::list<int, Alloc> xs(Alloc{pool});
    for (int i = 0; i < 20; ++i) {
        xs.push_back(i);
    }
    REQUIRE(xs.size() == 20);
    REQUIRE(xs.front() == 0);
    REQUIRE(xs.back() == 19);
    REQUIRE(pool.stats().alloc_count >= 20);
    xs.clear();
    REQUIRE(pool.stats().current_bytes == 0);
}

TEST_CASE("PoolAllocator works with small std::vector", "[pool][stl]") {
    hmp::FixedSizePool pool(64);
    using Alloc = hmp::PoolAllocator<int, hmp::FixedSizePool>;
    std::vector<int, Alloc> xs(Alloc{pool});
    xs.reserve(8);
    for (int i = 0; i < 8; ++i) {
        xs.push_back(i);
    }
    REQUIRE(xs.size() == 8);
    REQUIRE(xs[7] == 7);
    REQUIRE(pool.stats().alloc_count >= 1);
    REQUIRE_THROWS_AS(xs.reserve(32), std::bad_alloc);
}

#ifndef NDEBUG
TEST_CASE("FixedSizePool rejects foreign pointer", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    int                x = 0;
    REQUIRE_THROWS_AS(pool.deallocate(&x), std::invalid_argument);
}

TEST_CASE("FixedSizePool rejects misaligned pool pointer", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    void*              p          = pool.allocate();
    auto*              misaligned = static_cast<char*>(p) + 1;
    REQUIRE_THROWS_AS(pool.deallocate(misaligned), std::invalid_argument);
    pool.deallocate(p);
}

TEST_CASE("FixedSizePool rejects double free", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    void*              p = pool.allocate();
    pool.deallocate(p);
    REQUIRE_THROWS_AS(pool.deallocate(p), std::logic_error);
}
#endif
