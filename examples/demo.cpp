#include "memory_pool.h"

#include <iostream>
#include <vector>

int main() {
    constexpr std::size_t kBlock = 64;
    constexpr std::size_t kN     = 10000;

    hmp::FixedSizePool pool(kBlock);

    std::vector<void*> ptrs;
    ptrs.reserve(kN);
    for (std::size_t i = 0; i < kN; ++i) {
        void* p = pool.allocate();
        ptrs.push_back(p);
    }
    for (void* p : ptrs) pool.deallocate(p);

    const auto& s = pool.stats();
    std::cout << "highperf_memory_pool demo\n";
    std::cout << "  block_size         : " << pool.block_size() << " bytes\n";
    std::cout << "  alloc_count        : " << s.alloc_count << "\n";
    std::cout << "  free_count         : " << s.free_count << "\n";
    std::cout << "  cache_misses       : " << s.cache_misses << "\n";
    std::cout << "  current_bytes      : " << s.current_bytes << "\n";
    std::cout << "  peak_bytes         : " << s.peak_bytes << "\n";
    std::cout << "  total_bytes_served : " << s.total_bytes_served << "\n";
    return 0;
}
