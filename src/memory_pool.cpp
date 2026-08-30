#include "memory_pool.h"

#include <bit>
#include <cstdlib>
#include <new>
#include <vector>

#ifndef NDEBUG
#include <stdexcept>
#endif

#ifdef _MSC_VER
#include <malloc.h>
#endif

namespace hmp {

namespace {

std::size_t normalize_alignment(std::size_t alignment) {
    const std::size_t min_align = alignof(std::max_align_t);
    if (alignment < min_align) {
        alignment = min_align;
    }
    if ((alignment & (alignment - 1)) != 0) {
        alignment = std::bit_ceil(alignment);
    }
    return alignment;
}

std::size_t normalize_block_size(std::size_t block_size, std::size_t alignment) {
    if (block_size < sizeof(void*)) {
        block_size = sizeof(void*);
    }
    const std::size_t rem = block_size % alignment;
    if (rem != 0) {
        block_size += alignment - rem;
    }
    return block_size;
}

std::size_t chunk_byte_size(std::size_t block_size, std::size_t blocks_per_chunk,
                            std::size_t alignment) {
    std::size_t total = block_size * blocks_per_chunk;
    std::size_t rem   = total % alignment;
    if (rem != 0) total += alignment - rem;
    return total;
}

#ifndef NDEBUG
bool pointer_in_chunk(const char* p, const char* chunk_begin, std::size_t chunk_size,
                      std::size_t block_size) {
    if (p < chunk_begin || p >= chunk_begin + chunk_size) {
        return false;
    }
    const auto offset = static_cast<std::size_t>(p - chunk_begin);
    return offset % block_size == 0;
}

bool owns_pointer(const void* p, const std::vector<void*>& chunks, std::size_t block_size,
                  std::size_t blocks_per_chunk, std::size_t alignment) {
    const auto*       p_byte = static_cast<const char*>(p);
    const std::size_t size   = chunk_byte_size(block_size, blocks_per_chunk, alignment);
    for (void* c : chunks) {
        if (pointer_in_chunk(p_byte, static_cast<const char*>(c), size, block_size)) {
            return true;
        }
    }
    return false;
}
#endif

// 从系统申请一个 chunk：blocks_per_chunk 个 block_size 字节的对齐块。
void* alloc_chunk(std::size_t block_size, std::size_t blocks_per_chunk, std::size_t alignment) {
    const std::size_t total = chunk_byte_size(block_size, blocks_per_chunk, alignment);
#ifdef _MSC_VER
    void* raw = _aligned_malloc(total, alignment);
#else
    void* raw = std::aligned_alloc(alignment, total);
#endif
    if (!raw) throw std::bad_alloc();
    return raw;
}

void free_chunk(void* p) {
#ifdef _MSC_VER
    _aligned_free(p);
#else
    std::free(p);
#endif
}
} // namespace

FixedSizePool::FixedSizePool(std::size_t block_size, std::size_t blocks_per_chunk,
                             std::size_t alignment)
    : alignment_(normalize_alignment(alignment)),
      block_size_(normalize_block_size(block_size, alignment_)),
      blocks_per_chunk_(blocks_per_chunk == 0 ? 64 : blocks_per_chunk) {}

FixedSizePool::~FixedSizePool() {
    for (void* c : chunks_) {
        free_chunk(c);
    }
    chunks_.clear();
}

void* FixedSizePool::pop_free() {
    if (!free_list_) return nullptr;
    void* p    = free_list_;
    free_list_ = *static_cast<void**>(p); // freelist 链表指针存在块首
    return p;
}

void FixedSizePool::push_free(void* p) {
    *static_cast<void**>(p) = free_list_;
    free_list_              = p;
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
    void* p = nullptr;
    allocate_bulk(&p, 1);
    return p;
}

void FixedSizePool::deallocate(void* p) {
    if (!p) return;
    deallocate_bulk(&p, 1);
}

void FixedSizePool::allocate_bulk(void** out, std::size_t n) {
    if (n == 0) return;
    std::lock_guard<std::mutex> lk(mu_);
    for (std::size_t i = 0; i < n; ++i) {
        void* p = pop_free();
        if (!p) {
            grow();
            p = pop_free();
        }
        out[i] = p;
        stats_.alloc_count++;
        stats_.current_bytes += block_size_;
        stats_.total_bytes_served += block_size_;
        if (stats_.current_bytes > stats_.peak_bytes) {
            stats_.peak_bytes = stats_.current_bytes;
        }
#ifndef NDEBUG
        outstanding_.insert(p);
#endif
    }
}

void FixedSizePool::deallocate_bulk(void* const* in, std::size_t n) {
    if (n == 0) return;
    std::lock_guard<std::mutex> lk(mu_);
    for (std::size_t i = 0; i < n; ++i) {
        void* p = in[i];
        if (!p) continue;
#ifndef NDEBUG
        if (!owns_pointer(p, chunks_, block_size_, blocks_per_chunk_, alignment_)) {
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
}

} // namespace hmp
