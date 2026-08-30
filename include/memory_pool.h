#pragma once
// highperf_memory_pool - 高性能线程缓存内存池（C++20）
//
// 设计目标（对标海外 C++ 自由职业 portfolio）：
//   1. 线程本地缓存（ThreadCache）减少锁竞争，高并发下吞吐显著优于裸 new/delete。
//   2. 固定大小块（fixed-size block）分配/释放 O(1)，附带对齐保证。
//   3. 提供 sanitizer 友好的调试模式 + 统计接口（分配次数/命中率/当前占用）。
//   4. 附 Google Benchmark 对比 std::allocator / malloc，给出量化数字。
//
// 当前状态：v1 FixedSizePool（中心堆）+ v2 ThreadCachePool（TLS 包装）。设计见
// docs/design_threadcache.md。

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#include <vector>

#ifndef NDEBUG
#include <unordered_set>
#endif

namespace hmp {

struct PoolStats {
    std::size_t alloc_count{0};        // 总分配次数
    std::size_t free_count{0};         // 总释放次数
    std::size_t cache_hits{0};         // TLS 命中（未碰中心堆）
    std::size_t cache_misses{0};       // 向中心堆批量领取次数
    std::size_t current_bytes{0};      // 当前已分配、尚未归还的字节数
    std::size_t peak_bytes{0};         // current_bytes 历史峰值
    std::size_t total_bytes_served{0}; // 累计交给调用方的字节数（deallocate 不回退）
};

template<class T, class Pool>
class PoolDeleter {
public:
    PoolDeleter() = default;
    explicit PoolDeleter(Pool* pool) noexcept : pool_(pool) {}

    void operator()(T* p) const noexcept {
        if (!p) {
            return;
        }
        p->~T();
        if (pool_) {
            pool_->deallocate(p);
        }
    }

    Pool* pool() const noexcept {
        return pool_;
    }

private:
    Pool* pool_{nullptr};
};

template<class T, class Pool, class... Args>
std::unique_ptr<T, PoolDeleter<T, Pool>> make_pooled(Pool& pool, Args&&... args) {
    if (sizeof(T) > pool.block_size() || alignof(T) > pool.alignment()) {
        throw std::bad_alloc();
    }
    void* raw = pool.allocate();
    T*    obj = nullptr;
    try {
        obj = ::new (raw) T(std::forward<Args>(args)...);
    } catch (...) {
        pool.deallocate(raw);
        throw;
    }
    return std::unique_ptr<T, PoolDeleter<T, Pool>>(obj, PoolDeleter<T, Pool>(&pool));
}

// 固定块分配器：一次 allocate(n) 必须整段落进一个 block（list 节点 n=1；vector 需 n*sizeof(T) <=
// block_size）。
template<class T, class Pool>
class PoolAllocator {
public:
    using value_type                             = T;
    using propagate_on_container_copy_assignment = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;
    using propagate_on_container_swap            = std::true_type;
    using is_always_equal                        = std::false_type;

    template<class U>
    struct rebind {
        using other = PoolAllocator<U, Pool>;
    };

    explicit PoolAllocator(Pool& pool) noexcept : pool_(&pool) {}

    template<class U>
    PoolAllocator(const PoolAllocator<U, Pool>& other) noexcept : pool_(other.pool_) {}

    [[nodiscard]] T* allocate(std::size_t n) {
        if (n == 0) {
            return nullptr;
        }
        if (n > pool_->block_size() / sizeof(T) || alignof(T) > pool_->alignment()) {
            throw std::bad_alloc();
        }
        return static_cast<T*>(pool_->allocate());
    }

    void deallocate(T* p, std::size_t) noexcept {
        if (p) {
            pool_->deallocate(p);
        }
    }

    template<class U>
    bool operator==(const PoolAllocator<U, Pool>& other) const noexcept {
        return pool_ == other.pool_;
    }

    template<class U>
    bool operator!=(const PoolAllocator<U, Pool>& other) const noexcept {
        return !(*this == other);
    }

private:
    template<class, class>
    friend class PoolAllocator;
    Pool* pool_{nullptr};
};

// 固定大小内存池：每次 allocate() 返回 block_size 字节的对齐块。
// 线程安全：allocate/free 内部加锁（v1）；后续引入 ThreadCache 后热路径无锁。
class FixedSizePool {
public:
    // block_size 至少 sizeof(void*)，并向上取整为 alignment 的倍数，保证 chunk 内每块都对齐。
    // alignment 至少 alignof(max_align_t)，且为 2 的幂（std::aligned_alloc 要求）。
    explicit FixedSizePool(std::size_t block_size, std::size_t blocks_per_chunk = 64,
                           std::size_t alignment = alignof(std::max_align_t));
    ~FixedSizePool();

    FixedSizePool(const FixedSizePool&)            = delete;
    FixedSizePool& operator=(const FixedSizePool&) = delete;

    // 返回 block_size 字节、按 alignment 对齐的内存；失败抛 std::bad_alloc。
    void* allocate();
    void  deallocate(void* p);

    // 中心堆批量接口：一次加锁进出 n 块，供 ThreadCachePool 补给/归还。
    void allocate_bulk(void** out, std::size_t n);
    void deallocate_bulk(void* const* in, std::size_t n);

    const PoolStats& stats() const {
        return stats_;
    }
    std::size_t block_size() const {
        return block_size_;
    }
    std::size_t alignment() const {
        return alignment_;
    }

    template<class T, class... Args>
    std::unique_ptr<T, PoolDeleter<T, FixedSizePool>> make_unique(Args&&... args) {
        return make_pooled<T>(*this, std::forward<Args>(args)...);
    }

private:
    void  grow();             // 申请一个新 chunk 并挂到 freelist
    void* pop_free();         // 从 freelist 取一块
    void  push_free(void* p); // 归还一块到 freelist

private:
    std::size_t        alignment_;
    std::size_t        block_size_;
    std::size_t        blocks_per_chunk_;
    std::vector<void*> chunks_;             // 拥有已申请的原始内存块
    void*              free_list_{nullptr}; // 单链表空闲块（v1 简化）
    PoolStats          stats_;
    std::mutex         mu_; // v1 全局锁；ThreadCache 迭代后降级为中心堆锁
#ifndef NDEBUG
    std::unordered_set<void*> outstanding_; // 已分配、尚未归还的块（用于重复释放检测）
#endif
};

// TLS freelist + FixedSizePool 中心堆。热路径无锁；miss / 高水位才批量加锁。
// 同一线程不要交替使用两个 ThreadCachePool（切换会丢弃旧 TLS，见设计文档）。
class ThreadCachePool {
public:
    static constexpr std::size_t kDefaultBatch = 32;

    explicit ThreadCachePool(std::size_t block_size, std::size_t blocks_per_chunk = 64,
                             std::size_t alignment  = alignof(std::max_align_t),
                             std::size_t batch_size = kDefaultBatch);
    ~ThreadCachePool();

    ThreadCachePool(const ThreadCachePool&)            = delete;
    ThreadCachePool& operator=(const ThreadCachePool&) = delete;

    void* allocate();
    void  deallocate(void* p);

    PoolStats   stats() const;
    std::size_t block_size() const {
        return central_.block_size();
    }
    std::size_t alignment() const {
        return central_.alignment();
    }
    std::size_t batch_size() const {
        return batch_size_;
    }

    template<class T, class... Args>
    std::unique_ptr<T, PoolDeleter<T, ThreadCachePool>> make_unique(Args&&... args) {
        return make_pooled<T>(*this, std::forward<Args>(args)...);
    }

private:
    struct alignas(64) Cache {
        ThreadCachePool* owner{nullptr};
        void*            free_list{nullptr};
        std::size_t      count{0};
        std::size_t      alloc_count{0};
        std::size_t      free_count{0};
        std::size_t      hits{0};
        std::size_t      misses{0};
        std::int64_t     current_bytes{0};
        std::size_t      peak_bytes{0};
        std::size_t      total_bytes_served{0};

        ~Cache();
    };

    Cache&       local();
    void         fill_from_central(Cache& c);
    void         spill_to_central(Cache& c);
    void         detach_cache(Cache& c);
    static void  cache_push(Cache& c, void* p);
    static void* cache_pop(Cache& c);

    static thread_local Cache tls_;

    FixedSizePool             central_;
    std::size_t               batch_size_;
    std::atomic<std::size_t>  alloc_count_{0};
    std::atomic<std::size_t>  free_count_{0};
    std::atomic<std::size_t>  cache_hits_{0};
    std::atomic<std::size_t>  cache_misses_{0};
    std::atomic<std::int64_t> current_bytes_{0};
    std::atomic<std::size_t>  peak_bytes_{0};
    std::atomic<std::size_t>  total_bytes_served_{0};
};

} // namespace hmp
