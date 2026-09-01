#pragma once

#include <bit>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>

#ifdef _MSC_VER
#include <malloc.h>
#endif

namespace hmp::detail {

inline std::size_t normalize_alignment(std::size_t alignment) {
    // 下限是指针对齐：64 位 8、32 位 4。freelist 要在块里写 void*。
    // 不抬到 max_align_t（常见 16），否则 20 字节请求会变成 32。
    const std::size_t min_align = alignof(void*);
    if (alignment < min_align) {
        alignment = min_align;
    }
    if ((alignment & (alignment - 1)) != 0) {
        alignment = std::bit_ceil(alignment);
    }
    return alignment;
}

inline std::size_t system_alignment() {
    return alignof(void*);
}

inline std::size_t normalize_block_size(std::size_t block_size, std::size_t alignment) {
    if (block_size < sizeof(void*)) {
        block_size = sizeof(void*);
    }
    const std::size_t rem = block_size % alignment;
    if (rem != 0) {
        block_size += alignment - rem;
    }
    return block_size;
}

inline std::size_t chunk_byte_size(std::size_t block_size, std::size_t blocks_per_chunk,
                                   std::size_t alignment) {
    std::size_t total = block_size * blocks_per_chunk;
    std::size_t rem   = total % alignment;
    if (rem != 0) total += alignment - rem;
    return total;
}

inline void* alloc_chunk(std::size_t block_size, std::size_t blocks_per_chunk,
                         std::size_t alignment) {
    const std::size_t total = chunk_byte_size(block_size, blocks_per_chunk, alignment);
#ifdef _MSC_VER
    void* raw = _aligned_malloc(total, alignment);
#else
    void* raw = std::aligned_alloc(alignment, total);
#endif
    if (!raw) throw std::bad_alloc();
    return raw;
}

inline void free_chunk(void* p) {
#ifdef _MSC_VER
    _aligned_free(p);
#else
    std::free(p);
#endif
}

#ifndef NDEBUG
inline bool pointer_in_chunk(const char* p, const char* chunk_begin, std::size_t chunk_size,
                             std::size_t block_size) {
    if (p < chunk_begin || p >= chunk_begin + chunk_size) {
        return false;
    }
    const auto offset = static_cast<std::size_t>(p - chunk_begin);
    return offset % block_size == 0;
}

inline bool owns_pointer(const void* p, const std::vector<void*>& chunks, std::size_t block_size,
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

inline void list_push(void*& head, void* p) {
    *static_cast<void**>(p) = head;
    head                    = p;
}

inline void* list_pop(void*& head) {
    if (!head) return nullptr;
    void* p = head;
    head    = *static_cast<void**>(p);
    return p;
}

} // namespace hmp::detail
