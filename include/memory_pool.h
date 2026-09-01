#pragma once
// highperf_memory_pool - 高性能固定块内存池（C++20）
//
// FixedSizePool：非线程安全的定长池（chunk / freelist / grow / stats）。
// LockedPool：mutex + FixedSizePool，加锁后转发。
// ThreadCachePool：本线程一份 FixedSizePool；get / get_for 按尺寸取出。

#include <cstddef>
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
    std::size_t cache_hits{0};         // 未使用
    std::size_t cache_misses{0};       // grow 出的块数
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

// 定长块池：每次 allocate() 返回一块对齐内存。不是线程安全的。
class FixedSizePool {
public:
    // block_size 至少 sizeof(void*)，并向上取整为 alignment 的倍数。
    // 默认按指针对齐（64 位 8、32 位 4）。需要 16/32/64 时显式传入。
    explicit FixedSizePool(std::size_t block_size, std::size_t blocks_per_chunk = 64,
                           std::size_t alignment = alignof(void*));
    ~FixedSizePool();

    FixedSizePool(const FixedSizePool&)            = delete;
    FixedSizePool& operator=(const FixedSizePool&) = delete;

    void* allocate();
    void  deallocate(void* p);
    void  reserve(std::size_t n_blocks);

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

#ifndef NDEBUG
    bool owns(const void* p) const;
#endif

private:
    void  grow();
    void* pop_free();
    void  push_free(void* p);

    std::size_t        alignment_;
    std::size_t        block_size_;
    std::size_t        blocks_per_chunk_;
    std::vector<void*> chunks_;
    void*              free_list_{nullptr};
    PoolStats          stats_;
#ifndef NDEBUG
    std::unordered_set<void*> outstanding_;
#endif
};

// 线程安全的定长池：一把 mutex，调用内部 FixedSizePool。
class LockedPool {
public:
    explicit LockedPool(std::size_t block_size, std::size_t blocks_per_chunk = 64,
                        std::size_t alignment = alignof(void*));

    LockedPool(const LockedPool&)            = delete;
    LockedPool& operator=(const LockedPool&) = delete;

    void* allocate();
    void  deallocate(void* p);
    void  reserve(std::size_t n_blocks);

    PoolStats stats() const;

    std::size_t block_size() const {
        return inner_.block_size();
    }
    std::size_t alignment() const {
        return inner_.alignment();
    }

    template<class T, class... Args>
    std::unique_ptr<T, PoolDeleter<T, LockedPool>> make_unique(Args&&... args) {
        return make_pooled<T>(*this, std::forward<Args>(args)...);
    }

private:
    FixedSizePool      inner_;
    mutable std::mutex mu_;
};

// 本线程的定长池。不能直接构造；get(bytes) / get_for<T>() 从本线程表取出。
// 每个线程自己的 FixedSizePool，不要把引用交给别的线程（跨线程请用 LockedPool）。
class ThreadCachePool {
public:
    static ThreadCachePool& get(std::size_t bytes, std::size_t blocks_per_chunk = 64);

    template<class T>
    static ThreadCachePool& get_for() {
        return get(sizeof(T));
    }

    ThreadCachePool(const ThreadCachePool&)            = delete;
    ThreadCachePool& operator=(const ThreadCachePool&) = delete;

    void* allocate() {
        return inner_.allocate();
    }
    void deallocate(void* p) {
        inner_.deallocate(p);
    }
    void reserve(std::size_t n_blocks) {
        inner_.reserve(n_blocks);
    }

    const PoolStats& stats() const {
        return inner_.stats();
    }
    std::size_t block_size() const {
        return inner_.block_size();
    }
    std::size_t alignment() const {
        return inner_.alignment();
    }

    template<class T, class... Args>
    std::unique_ptr<T, PoolDeleter<T, ThreadCachePool>> make_unique(Args&&... args) {
        return make_pooled<T>(*this, std::forward<Args>(args)...);
    }

private:
    explicit ThreadCachePool(std::size_t block_size, std::size_t blocks_per_chunk);

    struct Tls;
    static Tls& tls();

    FixedSizePool inner_;
};

} // namespace hmp
