#include "memory_pool.h"
#include "pool_common.h"

#include <map>
#include <memory>

namespace hmp {

struct ThreadCachePool::Tls {
    std::map<std::size_t, std::unique_ptr<ThreadCachePool>> pools;
};

ThreadCachePool::Tls& ThreadCachePool::tls() {
    thread_local Tls t;
    return t;
}

ThreadCachePool::ThreadCachePool(std::size_t block_size, std::size_t blocks_per_chunk)
    : inner_(block_size, blocks_per_chunk, detail::system_alignment()) {}

ThreadCachePool& ThreadCachePool::get(std::size_t bytes, std::size_t blocks_per_chunk) {
    const std::size_t al    = detail::system_alignment();
    const std::size_t block = detail::normalize_block_size(bytes, al);

    auto& slot = tls().pools[block];
    if (!slot) {
        slot.reset(new ThreadCachePool(block, blocks_per_chunk));
    }
    return *slot;
}

} // namespace hmp
