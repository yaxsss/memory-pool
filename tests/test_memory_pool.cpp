#include "memory_pool.h"

#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <list>
#include <new>
#include <stdexcept>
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
        hmp::FixedSizePool pool(20);
        REQUIRE(pool.alignment() == alignof(void*));
        if (alignof(void*) == 8) {
            REQUIRE(pool.block_size() == 24);
        } else {
            REQUIRE(pool.block_size() == 20);
        }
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

TEST_CASE("FixedSizePool reserve pre-grows chunks", "[pool]") {
    hmp::FixedSizePool pool(32, 8);
    pool.reserve(100);
    REQUIRE(pool.stats().cache_misses >= 100);
    void* p = pool.allocate();
    REQUIRE(p != nullptr);
    pool.deallocate(p);
    REQUIRE(pool.stats().alloc_count == 1);
}

TEST_CASE("LockedPool basic alloc/free", "[pool]") {
    hmp::LockedPool pool(32);
    void*           p1 = pool.allocate();
    void*           p2 = pool.allocate();
    REQUIRE(p1 != nullptr);
    REQUIRE(p2 != nullptr);
    REQUIRE(p1 != p2);
    pool.deallocate(p1);
    pool.deallocate(p2);
    REQUIRE(pool.stats().alloc_count == 2);
    REQUIRE(pool.stats().free_count == 2);
}

TEST_CASE("LockedPool stats peak_bytes and total_bytes_served", "[pool][stats]") {
    hmp::LockedPool pool(32);
    const auto      bs = pool.block_size();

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

TEST_CASE("LockedPool alignment guarantee", "[pool][align]") {
    const std::size_t alignments[] = {8, 16, 32, 64};
    for (const auto alignment : alignments) {
        hmp::LockedPool pool(24, 8, alignment);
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

TEST_CASE("LockedPool reserve forwards to FixedSizePool", "[pool]") {
    hmp::LockedPool pool(32, 8);
    pool.reserve(100);
    REQUIRE(pool.stats().cache_misses >= 100);
    void* p = pool.allocate();
    REQUIRE(p != nullptr);
    pool.deallocate(p);
}

TEST_CASE("LockedPool rounds block_size up", "[pool][align]") {
    {
        hmp::LockedPool pool(1);
        REQUIRE(pool.block_size() >= sizeof(void*));
        REQUIRE(pool.block_size() % pool.alignment() == 0);
    }
    {
        hmp::LockedPool pool(40, 64, 64);
        REQUIRE(pool.block_size() == 64);
        REQUIRE(pool.block_size() % pool.alignment() == 0);
    }
    {
        hmp::LockedPool pool(64, 64, 64);
        REQUIRE(pool.block_size() == 64);
    }
    {
        hmp::LockedPool pool(65, 64, 64);
        REQUIRE(pool.block_size() == 128);
    }
}

TEST_CASE("ThreadCachePool basic alloc/free and user stats", "[tcache]") {
    auto&      pool = hmp::ThreadCachePool::get(32, 64);
    const auto bs   = pool.block_size();

    void* p1 = pool.allocate();
    void* p2 = pool.allocate();
    REQUIRE(p1 != nullptr);
    REQUIRE(p2 != nullptr);
    REQUIRE(p1 != p2);
    REQUIRE(pool.stats().alloc_count == 2);
    REQUIRE(pool.stats().current_bytes == bs * 2);

    pool.deallocate(p1);
    pool.deallocate(p2);
    REQUIRE(pool.stats().free_count == 2);
    REQUIRE(pool.stats().current_bytes == 0);
    REQUIRE(pool.stats().peak_bytes == bs * 2);
    REQUIRE(pool.stats().total_bytes_served == bs * 2);
}

TEST_CASE("ThreadCachePool::get rounds 20 and 21 to the same system-aligned pool",
          "[tcache][sizes]") {
    auto& a = hmp::ThreadCachePool::get(20);
    auto& b = hmp::ThreadCachePool::get(21);
    REQUIRE(&a == &b);
    REQUIRE(a.block_size() % a.alignment() == 0);
    REQUIRE(a.block_size() >= 21);
    REQUIRE(a.alignment() == alignof(void*));
    if (alignof(void*) == 8) {
        REQUIRE(a.block_size() == 24);
    }
}

TEST_CASE("ThreadCachePool::get is per-thread", "[tcache][thread]") {
    auto& mine = hmp::ThreadCachePool::get(32);
    REQUIRE(&hmp::ThreadCachePool::get(32) == &mine);

    std::atomic<hmp::ThreadCachePool*> other{nullptr};
    std::atomic<bool>                  done{false};
    std::thread                        t([&] {
        other.store(&hmp::ThreadCachePool::get(32), std::memory_order_release);
        while (!done.load(std::memory_order_acquire)) {}
    });
    while (other.load(std::memory_order_acquire) == nullptr) {}
    REQUIRE(other.load(std::memory_order_acquire) != &mine);
    done.store(true, std::memory_order_release);
    t.join();
}

TEST_CASE("ThreadCachePool reserve pre-grows chunks", "[tcache]") {
    auto& pool = hmp::ThreadCachePool::get(256);
    pool.reserve(4096);
    void* p = pool.allocate();
    REQUIRE(p != nullptr);
    pool.deallocate(p);
    REQUIRE(pool.stats().alloc_count == 1);
}

TEST_CASE("ThreadCachePool uses system alignment", "[tcache][align]") {
    auto& pool = hmp::ThreadCachePool::get(40, 8);
    REQUIRE(pool.block_size() % pool.alignment() == 0);
    REQUIRE(pool.block_size() >= 40);
    std::vector<void*> ptrs;
    for (int i = 0; i < 10; ++i) {
        void* p = pool.allocate();
        REQUIRE(reinterpret_cast<std::uintptr_t>(p) % pool.alignment() == 0);
        ptrs.push_back(p);
    }
    for (void* p : ptrs) {
        pool.deallocate(p);
    }
}

TEST_CASE("LockedPool concurrent alloc/free on N threads", "[pool][thread]") {
    constexpr int   kThreads   = 8;
    constexpr int   kPerThread = 128;
    hmp::LockedPool pool(64, 32);

    std::atomic<int>         failures{0};
    std::vector<std::thread> ts;
    ts.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        ts.emplace_back([&, t] {
            std::vector<void*> ptrs;
            ptrs.reserve(kPerThread);
            for (int i = 0; i < kPerThread; ++i) {
                void* p = pool.allocate();
                if (p == nullptr || (reinterpret_cast<std::uintptr_t>(p) % pool.alignment()) != 0) {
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

TEST_CASE("ThreadCachePool each thread get()s its own pool", "[tcache][thread]") {
    constexpr int kThreads   = 8;
    constexpr int kPerThread = 128;

    std::atomic<int>         failures{0};
    std::vector<std::thread> ts;
    ts.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        ts.emplace_back([t, &failures] {
            auto&              pool = hmp::ThreadCachePool::get(64, 32);
            std::vector<void*> ptrs;
            ptrs.reserve(kPerThread);
            for (int i = 0; i < kPerThread; ++i) {
                void* p = pool.allocate();
                if (p == nullptr || (reinterpret_cast<std::uintptr_t>(p) % pool.alignment()) != 0) {
                    failures.fetch_add(1, std::memory_order_relaxed);
                    return;
                }
                *static_cast<std::uint64_t*>(p) =
                    (static_cast<std::uint64_t>(t + 1) << 32) | static_cast<std::uint32_t>(i);
                ptrs.push_back(p);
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
            if (pool.stats().alloc_count != static_cast<std::size_t>(kPerThread) ||
                pool.stats().free_count != static_cast<std::size_t>(kPerThread) ||
                pool.stats().current_bytes != 0) {
                failures.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (auto& th : ts) {
        th.join();
    }
    REQUIRE(failures.load() == 0);
}

TEST_CASE("ThreadCachePool two sizes on one thread stay isolated", "[tcache]") {
    auto& small = hmp::ThreadCachePool::get(32, 64);
    auto& large = hmp::ThreadCachePool::get(128, 64);

    void* a = small.allocate();
    void* b = large.allocate();
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(a != b);
    REQUIRE(&small != &large);

    small.deallocate(a);
    large.deallocate(b);

    void* a2 = small.allocate();
    REQUIRE(a2 == a);
    small.deallocate(a2);
}

TEST_CASE("LockedPool unique pointers then cross-thread free", "[pool][thread]") {
    constexpr int   kThreads   = 4;
    constexpr int   kPerThread = 64;
    hmp::LockedPool pool(48, 64);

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

TEST_CASE("LockedPool make_unique constructs and deletes via pool", "[pool][stl]") {
    Tracer::lives = 0;
    hmp::LockedPool pool(64);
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
    auto& pool = hmp::ThreadCachePool::get(144);
    struct Big {
        char buf[512];
    };
    REQUIRE_THROWS_AS(pool.make_unique<Big>(), std::bad_alloc);
    REQUIRE(pool.stats().alloc_count == 0);
}

TEST_CASE("PoolAllocator works with std::list", "[pool][stl]") {
    hmp::LockedPool pool(128);
    using Alloc = hmp::PoolAllocator<int, hmp::LockedPool>;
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
    hmp::LockedPool pool(64);
    using Alloc = hmp::PoolAllocator<int, hmp::LockedPool>;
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

TEST_CASE("LockedPool rejects foreign pointer", "[pool][debug]") {
    hmp::LockedPool pool(32);
    int             x = 0;
    REQUIRE_THROWS_AS(pool.deallocate(&x), std::invalid_argument);
}

TEST_CASE("LockedPool rejects misaligned pool pointer", "[pool][debug]") {
    hmp::LockedPool pool(32);
    void*           p          = pool.allocate();
    auto*           misaligned = static_cast<char*>(p) + 1;
    REQUIRE_THROWS_AS(pool.deallocate(misaligned), std::invalid_argument);
    pool.deallocate(p);
}

TEST_CASE("LockedPool rejects double free", "[pool][debug]") {
    hmp::LockedPool pool(32);
    void*           p = pool.allocate();
    pool.deallocate(p);
    REQUIRE_THROWS_AS(pool.deallocate(p), std::logic_error);
}

TEST_CASE("ThreadCachePool rejects foreign pointer", "[tcache][debug]") {
    auto& pool = hmp::ThreadCachePool::get(176);
    int   x    = 0;
    REQUIRE_THROWS_AS(pool.deallocate(&x), std::invalid_argument);
}

TEST_CASE("ThreadCachePool rejects cross-pool free", "[tcache][debug]") {
    auto& a = hmp::ThreadCachePool::get(192);
    auto& b = hmp::ThreadCachePool::get(208);
    void* p = a.allocate();
    REQUIRE_THROWS_AS(b.deallocate(p), std::invalid_argument);
    a.deallocate(p);
}
#endif
