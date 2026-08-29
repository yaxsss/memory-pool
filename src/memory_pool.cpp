#include "memory_pool.h"

#include <cstdlib>
#include <new>
#include <stdexcept>

namespace hmp {

namespace {
// 从系统申请一个 chunk：blocks_per_chunk 个 block_size 字节的对齐块。
// 使用 aligned_alloc（C++17+）保证对齐；返回的是需要由 free() 释放的原始块。
void* alloc_chunk(std::size_t block_size, std::size_t blocks_per_chunk, std::size_t alignment) {
    std::size_t total = block_size * blocks_per_chunk;
    // aligned_alloc 要求 size 为 alignment 的倍数。
    std::size_t rem = total % alignment;
    if (rem != 0) total += alignment - rem;
    void* raw = aligned_alloc(alignment, total);
    if (!raw) throw std::bad_alloc();
    return raw;
}
} // namespace

FixedSizePool::FixedSizePool(std::size_t block_size, std::size_t blocks_per_chunk, std::size_t alignment)
    : block_size_(block_size < sizeof(void*) ? sizeof(void*) : block_size),
      blocks_per_chunk_(blocks_per_chunk == 0 ? 64 : blocks_per_chunk),
      alignment_(alignment < alignof(std::max_align_t) ? alignof(std::max_align_t) : alignment) {}

FixedSizePool::~FixedSizePool() {
    for (void* c : chunks_) {
        free(c);
    }
    chunks_.clear();
}

void* FixedSizePool::pop_free() {
    if (!free_list_) return nullptr;
    void* p = free_list_;
    free_list_ = *static_cast<void**>(p); // freelist 链表指针存在块首
    return p;
}

void FixedSizePool::push_free(void* p) {
    *static_cast<void**>(p) = free_list_;
    free_list_ = p;
}

void FixedSizePool::grow() {
    void* chunk = alloc_chunk(block_size_, blocks_per_chunk_, alignment_);
    chunks_.push_back(chunk);
    stats_.cache_misses += blocks_per_chunk_;
    for (std::size_t i = 0; i < blocks_per_chunk_; ++i) {
        void* block = static_cast<char*>(chunk) + i * block_size_;
        push_free(block);
    }
}

void* FixedSizePool::allocate() {
    std::lock_guard<std::mutex> lk(mu_);
    void* p = pop_free();
    if (!p) {
        grow();
        p = pop_free();
    }
    stats_.alloc_count++;
    stats_.current_bytes += block_size_;
    return p;
}

void FixedSizePool::deallocate(void* p) {
    if (!p) return;
    std::lock_guard<std::mutex> lk(mu_);
    push_free(p);
    stats_.free_count++;
    stats_.current_bytes -= block_size_;
}

} // namespace hmp
