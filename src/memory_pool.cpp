#include "memory_pool.h"
#include "pool_common.h"

#ifndef NDEBUG
#include <stdexcept>
#endif

namespace hmp {

FixedSizePool::FixedSizePool(std::size_t block_size, std::size_t blocks_per_chunk,
                             std::size_t alignment)
    : alignment_(detail::normalize_alignment(alignment)),
      block_size_(detail::normalize_block_size(block_size, alignment_)),
      blocks_per_chunk_(blocks_per_chunk == 0 ? 64 : blocks_per_chunk) {}

FixedSizePool::~FixedSizePool() {
    for (void* c : chunks_) {
        detail::free_chunk(c);
    }
    chunks_.clear();
}

void* FixedSizePool::pop_free() {
    return detail::list_pop(free_list_);
}

void FixedSizePool::push_free(void* p) {
    detail::list_push(free_list_, p);
}

void FixedSizePool::grow() {
    void* chunk = detail::alloc_chunk(block_size_, blocks_per_chunk_, alignment_);
    chunks_.push_back(chunk);
    stats_.cache_misses += blocks_per_chunk_;
    for (std::size_t i = 0; i < blocks_per_chunk_; ++i) {
        void* block = static_cast<char*>(chunk) + i * block_size_;
        push_free(block);
    }
}

void FixedSizePool::reserve(std::size_t n_blocks) {
    if (n_blocks == 0) return;
    while (chunks_.size() * blocks_per_chunk_ < n_blocks) {
        grow();
    }
}

void* FixedSizePool::allocate() {
    void* p = pop_free();
    if (!p) {
        grow();
        p = pop_free();
    }
    stats_.alloc_count++;
    stats_.current_bytes += block_size_;
    stats_.total_bytes_served += block_size_;
    if (stats_.current_bytes > stats_.peak_bytes) {
        stats_.peak_bytes = stats_.current_bytes;
    }
#ifndef NDEBUG
    outstanding_.insert(p);
#endif
    return p;
}

void FixedSizePool::deallocate(void* p) {
    if (!p) return;
#ifndef NDEBUG
    if (!owns(p)) {
        throw std::invalid_argument("pointer does not belong to this pool");
    }
    if (outstanding_.erase(p) == 0) {
        throw std::logic_error("double free or pointer was not allocated from this pool");
    }
#endif
    push_free(p);
    stats_.free_count++;
    stats_.current_bytes -= block_size_;
}

#ifndef NDEBUG
bool FixedSizePool::owns(const void* p) const {
    return detail::owns_pointer(p, chunks_, block_size_, blocks_per_chunk_, alignment_);
}
#endif

LockedPool::LockedPool(std::size_t block_size, std::size_t blocks_per_chunk, std::size_t alignment)
    : inner_(block_size, blocks_per_chunk, alignment) {}

void* LockedPool::allocate() {
    std::lock_guard<std::mutex> lk(mu_);
    return inner_.allocate();
}

void LockedPool::deallocate(void* p) {
    if (!p) return;
    std::lock_guard<std::mutex> lk(mu_);
    inner_.deallocate(p);
}

void LockedPool::reserve(std::size_t n_blocks) {
    std::lock_guard<std::mutex> lk(mu_);
    inner_.reserve(n_blocks);
}

PoolStats LockedPool::stats() const {
    std::lock_guard<std::mutex> lk(mu_);
    return inner_.stats();
}

} // namespace hmp
