#include "memory_pool.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>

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

TEST_CASE("FixedSizePool alignment", "[pool]") {
    hmp::FixedSizePool pool(64, 64, 64);
    void* p = pool.allocate();
    REQUIRE(reinterpret_cast<std::uintptr_t>(p) % 64 == 0);
    pool.deallocate(p);
}
