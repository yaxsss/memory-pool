# highperf_memory_pool

> High-performance, thread-friendly fixed-size memory pool for C++20 — built as a portfolio piece for freelance C++ engagements (quant / embedded / low-latency).

A `FixedSizePool` allocator that serves fixed-size, aligned blocks from chunked batches, with:
- **O(1)** allocation/deallocation in the common path
- Configurable block size, blocks-per-chunk and alignment
- Built-in **statistics** (alloc/free count, cache hits/misses, current / peak / total bytes served)
- Sanitizer-friendly design; unit tests via Catch2
- Google Benchmark harness comparing pool vs `operator new`

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Run

```bash
./build/pool_demo      # demo + live stats
ctest --test-dir build # unit tests
./build/pool_bench     # benchmark (requires libbenchmark-dev / brew install google-benchmark)
```

## API

`hmp::FixedSizePool` (v1 / central heap) and `hmp::ThreadCachePool` (v2 TLS wrapper) — include [`include/memory_pool.h`](include/memory_pool.h). Design: [`docs/design_threadcache.md`](docs/design_threadcache.md).

| Method | Description |
| --- | --- |
| `FixedSizePool(block_size, blocks_per_chunk = 64, alignment = alignof(max_align_t))` | `block_size` is raised to at least `sizeof(void*)` and rounded up to a multiple of `alignment`. `alignment` is at least `alignof(max_align_t)` and a power of two. |
| `void* allocate()` | One aligned block of `block_size()` bytes. Throws `std::bad_alloc` on failure. |
| `void deallocate(void* p)` | Returns a block to the pool. `nullptr` is a no-op. In Debug, foreign / misaligned / double-free pointers throw. |
| `const PoolStats& stats() const` | Counters below. |
| `block_size()` / `alignment()` | Effective (normalized) values. |
| `ThreadCachePool(...)` | Same size/align rules; extra `batch_size` (default 32). Fast path is per-thread freelist; `FixedSizePool` is the locked central heap. |
| `ThreadCachePool::stats()` | By value. `cache_hits` / `cache_misses` count TLS vs central-heap trips. |

`PoolStats`: `alloc_count`, `free_count`, `cache_hits`, `cache_misses`, `current_bytes`, `peak_bytes` (high-water mark of `current_bytes`), `total_bytes_served` (cumulative; `deallocate` does not decrease it).

```cpp
#include "memory_pool.h"

hmp::FixedSizePool pool(64);          // 64-byte blocks, default chunk/alignment
void* p = pool.allocate();
pool.deallocate(p);

const auto& s = pool.stats();
// s.peak_bytes, s.total_bytes_served, s.current_bytes, ...
```

### Example output (`./build/pool_demo`)

Allocates 10,000 blocks of 64 bytes, then frees them all:

```
highperf_memory_pool demo
  block_size         : 64 bytes
  alloc_count        : 10000
  free_count         : 10000
  cache_misses       : 10048
  current_bytes      : 0
  peak_bytes         : 640000
  total_bytes_served : 640000
```

`peak_bytes` / `total_bytes_served` = 10000 × 64. `current_bytes` is 0 after the matching frees. `cache_misses` is 10048 because the pool grows in chunks of 64 (`ceil(10000/64) × 64`).

## Sanitizers (ASan / UBSan)

Use a **separate** build directory; always prefer **Debug** for sanitizer runs.

**Linux / macOS (Clang, recommended — ASan + UBSan):**

```bash
cmake -S . -B build-asan \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_COMPILER=clang++ \
  -DENABLE_SANITIZERS=ON
cmake --build build-asan -j
ctest --test-dir build-asan --output-on-failure
```

**Windows (MSVC — AddressSanitizer only):**

1. Install **「C++ AddressSanitizer」** (`Microsoft.VisualStudio.Component.VC.Asan`) via Visual Studio Installer  
   (Individual components → search “Address Sanitizer”).
2. Configure will **fail early** if `clang_rt.asan_dynamic-x86_64.dll` is missing (avoids `ctest` exit `0xc0000135`).
3. The ASan DLL is copied next to each executable at build time.

For full ASan + UBSan, use WSL/Linux with Clang (command above).

```powershell
cmake -S . -B build-asan -DENABLE_SANITIZERS=ON
cmake --build build-asan --config Debug --target pool_tests
ctest --test-dir build-asan -C Debug --output-on-failure
```

## Status

Iteration v1 (single-threaded freelist + global lock) is in place. See [`PLAN.md`](PLAN.md) for the 14-day roadmap to a thread-cached, benchmark-backed portfolio-ready allocator.

## License

MIT
