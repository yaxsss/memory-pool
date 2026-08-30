#include "memory_pool.h"

#include <algorithm>
#include <vector>

namespace hmp {

thread_local ThreadCachePool::Cache ThreadCachePool::tls_{};

void ThreadCachePool::cache_push(Cache& c, void* p) {
    *static_cast<void**>(p) = c.free_list;
    c.free_list             = p;
    ++c.count;
}

void* ThreadCachePool::cache_pop(Cache& c) {
    void* p     = c.free_list;
    c.free_list = *static_cast<void**>(p);
    --c.count;
    return p;
}

void ThreadCachePool::detach_cache(Cache& c) {
    if (c.owner != this) {
        return;
    }
    alloc_count_.fetch_add(c.alloc_count, std::memory_order_relaxed);
    free_count_.fetch_add(c.free_count, std::memory_order_relaxed);
    cache_hits_.fetch_add(c.hits, std::memory_order_relaxed);
    cache_misses_.fetch_add(c.misses, std::memory_order_relaxed);
    current_bytes_.fetch_add(c.current_bytes, std::memory_order_relaxed);
    total_bytes_served_.fetch_add(c.total_bytes_served, std::memory_order_relaxed);
    auto peak = peak_bytes_.load(std::memory_order_relaxed);
    while (c.peak_bytes > peak &&
           !peak_bytes_.compare_exchange_weak(peak, c.peak_bytes, std::memory_order_relaxed)) {}
    c.owner              = nullptr;
    c.free_list          = nullptr;
    c.count              = 0;
    c.alloc_count        = 0;
    c.free_count         = 0;
    c.hits               = 0;
    c.misses             = 0;
    c.current_bytes      = 0;
    c.peak_bytes         = 0;
    c.total_bytes_served = 0;
}

ThreadCachePool::Cache::~Cache() {
    if (owner) {
        owner->detach_cache(*this);
    }
}

ThreadCachePool::ThreadCachePool(std::size_t block_size, std::size_t blocks_per_chunk,
                                 std::size_t alignment, std::size_t batch_size)
    : central_(block_size, blocks_per_chunk, alignment),
      batch_size_(batch_size == 0 ? kDefaultBatch : batch_size) {}

ThreadCachePool::~ThreadCachePool() {
    if (tls_.owner == this) {
        detach_cache(tls_);
    }
}

ThreadCachePool::Cache& ThreadCachePool::local() {
    if (tls_.owner != this) {
        if (tls_.owner) {
            tls_.owner->detach_cache(tls_);
        }
        tls_.owner = this;
    }
    return tls_;
}

void ThreadCachePool::fill_from_central(Cache& c) {
    std::vector<void*> batch(batch_size_);
    central_.allocate_bulk(batch.data(), batch.size());
    for (void* p : batch) {
        cache_push(c, p);
    }
}

void ThreadCachePool::spill_to_central(Cache& c) {
    const std::size_t n = batch_size_ < c.count ? batch_size_ : c.count;
    if (n == 0) return;
    std::vector<void*> batch(n);
    for (std::size_t i = 0; i < n; ++i) {
        batch[i] = cache_pop(c);
    }
    central_.deallocate_bulk(batch.data(), n);
}

void* ThreadCachePool::allocate() {
    Cache& c = local();
    if (!c.free_list) {
        fill_from_central(c);
        ++c.misses;
    } else {
        ++c.hits;
    }
    void* p = cache_pop(c);

    const auto bs = static_cast<std::int64_t>(central_.block_size());
    ++c.alloc_count;
    c.total_bytes_served += static_cast<std::size_t>(bs);
    c.current_bytes += bs;
    if (c.current_bytes > 0 && static_cast<std::size_t>(c.current_bytes) > c.peak_bytes) {
        c.peak_bytes = static_cast<std::size_t>(c.current_bytes);
    }
    return p;
}

void ThreadCachePool::deallocate(void* p) {
    if (!p) return;
    Cache& c = local();
    cache_push(c, p);

    ++c.free_count;
    c.current_bytes -= static_cast<std::int64_t>(central_.block_size());

    if (c.count > batch_size_ * 2) {
        spill_to_central(c);
    }
}

PoolStats ThreadCachePool::stats() const {
    PoolStats s;
    s.alloc_count        = alloc_count_.load(std::memory_order_relaxed);
    s.free_count         = free_count_.load(std::memory_order_relaxed);
    s.cache_hits         = cache_hits_.load(std::memory_order_relaxed);
    s.cache_misses       = cache_misses_.load(std::memory_order_relaxed);
    auto current         = current_bytes_.load(std::memory_order_relaxed);
    s.peak_bytes         = peak_bytes_.load(std::memory_order_relaxed);
    s.total_bytes_served = total_bytes_served_.load(std::memory_order_relaxed);

    if (tls_.owner == this) {
        s.alloc_count += tls_.alloc_count;
        s.free_count += tls_.free_count;
        s.cache_hits += tls_.hits;
        s.cache_misses += tls_.misses;
        current += tls_.current_bytes;
        s.peak_bytes = std::max(s.peak_bytes, tls_.peak_bytes);
        s.total_bytes_served += tls_.total_bytes_served;
    }
    s.current_bytes = current > 0 ? static_cast<std::size_t>(current) : 0;
    return s;
}

} // namespace hmp
