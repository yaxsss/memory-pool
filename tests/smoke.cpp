// 自包含冒烟测试：不依赖 Catch2，验证基本分配/释放/对齐/统计。
#include "memory_pool.h"
#include <cstdint>
#include <iostream>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "FAIL: " #cond " @ line " << __LINE__ << "\n";                            \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main() {
    {
        hmp::FixedSizePool pool(32);
        void*              p1 = pool.allocate();
        void*              p2 = pool.allocate();
        CHECK(p1 != nullptr);
        CHECK(p2 != nullptr);
        CHECK(p1 != p2);
        pool.deallocate(p1);
        pool.deallocate(p2);
        CHECK(pool.stats().alloc_count == 2);
        CHECK(pool.stats().free_count == 2);
    }
    {
        hmp::LockedPool pool(32);
        void*           p1 = pool.allocate();
        void*           p2 = pool.allocate();
        CHECK(p1 != nullptr);
        CHECK(p2 != nullptr);
        CHECK(p1 != p2);
        pool.deallocate(p1);
        pool.deallocate(p2);
        CHECK(pool.stats().alloc_count == 2);
        CHECK(pool.stats().free_count == 2);
    }
    {
        hmp::LockedPool pool(40, 8, 64);
        CHECK(pool.block_size() == 64);
        void* ptrs[16];
        for (int i = 0; i < 16; ++i) {
            ptrs[i] = pool.allocate();
            CHECK(reinterpret_cast<std::uintptr_t>(ptrs[i]) % 64 == 0);
        }
        for (int i = 0; i < 16; ++i) {
            pool.deallocate(ptrs[i]);
        }
    }
    {
        // 批量 + 统计
        hmp::LockedPool pool(128);
        for (int i = 0; i < 1000; ++i) pool.deallocate(pool.allocate());
        CHECK(pool.stats().alloc_count == 1000);
        CHECK(pool.stats().free_count == 1000);
        CHECK(pool.stats().current_bytes == 0);
        CHECK(pool.stats().peak_bytes == pool.block_size());
        CHECK(pool.stats().total_bytes_served == pool.block_size() * 1000);
    }
    std::cout << "smoke tests: PASS\n";
    return 0;
}
