#pragma once
// highperf_memory_pool - 高性能线程缓存内存池（C++20）
//
// 设计目标（对标海外 C++ 自由职业 portfolio）：
//   1. 线程本地缓存（ThreadCache）减少锁竞争，高并发下吞吐显著优于裸 new/delete。
//   2. 固定大小块（fixed-size block）分配/释放 O(1)，附带对齐保证。
//   3. 提供 sanitizer 友好的调试模式 + 统计接口（分配次数/命中率/当前占用）。
//   4. 附 Google Benchmark 对比 std::allocator / malloc，给出量化数字。
//
// 当前状态：接口骨架 + 简化实现（单线程 freelist），后续按 PLAN.md 迭代为线程缓存版。

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#ifndef NDEBUG
#include <unordered_set>
#endif

namespace hmp {

struct PoolStats {
    std::size_t alloc_count{0};         // 总分配次数
    std::size_t free_count{0};          // 总释放次数
    std::size_t cache_hits{0};          // 线程缓存命中（迭代后生效）
    std::size_t cache_misses{0};        // 回退中心堆次数
    std::size_t current_bytes{0};       // 当前已分配、尚未归还的字节数
    std::size_t peak_bytes{0};          // current_bytes 历史峰值
    std::size_t total_bytes_served{0};  // 累计交给调用方的字节数（deallocate 不回退）
};

// 固定大小内存池：每次 allocate() 返回 block_size 字节的对齐块。
// 线程安全：allocate/free 内部加锁（v1）；后续引入 ThreadCache 后热路径无锁。
class FixedSizePool {
public:
    // block_size 至少 sizeof(void*)，并向上取整为 alignment 的倍数，保证 chunk 内每块都对齐。
    // alignment 至少 alignof(max_align_t)，且为 2 的幂（std::aligned_alloc 要求）。
    explicit FixedSizePool(std::size_t block_size,
                           std::size_t blocks_per_chunk = 64,
                           std::size_t alignment = alignof(std::max_align_t));
    ~FixedSizePool();

    FixedSizePool(const FixedSizePool&) = delete;
    FixedSizePool& operator=(const FixedSizePool&) = delete;

    // 返回 block_size 字节、按 alignment 对齐的内存；失败抛 std::bad_alloc。
    void* allocate();
    void  deallocate(void* p);

    const PoolStats& stats() const { return stats_; }
    std::size_t      block_size() const { return block_size_; }
    std::size_t      alignment() const { return alignment_; }

private:
    void  grow();                  // 申请一个新 chunk 并挂到 freelist
    void* pop_free();              // 从 freelist 取一块
    void  push_free(void* p);      // 归还一块到 freelist

private:
    std::size_t         alignment_;
    std::size_t         block_size_;
    std::size_t         blocks_per_chunk_;
    std::vector<void*>  chunks_;   // 拥有已申请的原始内存块
    void*               free_list_{nullptr}; // 单链表空闲块（v1 简化）
    PoolStats           stats_;
    std::mutex          mu_;       // v1 全局锁；ThreadCache 迭代后降级为中心堆锁
#ifndef NDEBUG
    std::unordered_set<void*> outstanding_; // 已分配、尚未归还的块（用于重复释放检测）
#endif
};

} // namespace hmp
