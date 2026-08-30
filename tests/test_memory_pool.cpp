#include "memory_pool.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <vector>

TEST_CASE("FixedSizePool basic alloc/free", "[pool]") {
    hmp::FixedSizePool pool(32);
    void* p1 = pool.allocate();
    void* p2 = pool.allocate();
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
    const auto bs = pool.block_size();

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
            void* p = pool.allocate();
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

#ifndef NDEBUG
TEST_CASE("FixedSizePool rejects foreign pointer", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    int x = 0;
    REQUIRE_THROWS_AS(pool.deallocate(&x), std::invalid_argument);
}

TEST_CASE("FixedSizePool rejects misaligned pool pointer", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    void* p = pool.allocate();
    auto* misaligned = static_cast<char*>(p) + 1;
    REQUIRE_THROWS_AS(pool.deallocate(misaligned), std::invalid_argument);
    pool.deallocate(p);
}

TEST_CASE("FixedSizePool rejects double free", "[pool][debug]") {
    hmp::FixedSizePool pool(32);
    void* p = pool.allocate();
    pool.deallocate(p);
    REQUIRE_THROWS_AS(pool.deallocate(p), std::logic_error);
}
#endif
