# highperf_memory_pool

> High-performance, thread-friendly fixed-size memory pool for C++20 — built as a portfolio piece for freelance C++ engagements (quant / embedded / low-latency).

`FixedSizePool` (v1) + `ThreadCachePool` (v2 TLS cache) serve **one fixed block size** from chunked batches:

- **O(1)** allocate/free on the common path
- Configurable block size, blocks-per-chunk, alignment (block size is rounded up)
- **Statistics**: alloc/free, cache hits/misses, current / peak / total bytes served
- `make_unique<T>()` and `PoolAllocator` for RAII / STL node containers
- Catch2 tests + ASan/UBSan; Google Benchmark vs `operator new` and v1 vs v2

## Design

v1: one freelist + one mutex (correctness / central heap).  
v2: per-thread freelist; the lock is only taken to move a **batch** to/from `FixedSizePool`.

```mermaid
flowchart LR
    T1["Thread A — TLS"]
    T2["Thread B — TLS"]
    CH["CentralHeap — FixedSizePool + mutex"]
    OS["aligned_alloc"]
    T1 -->|"miss: allocate_bulk"| CH
    T2 -->|"overflow: deallocate_bulk"| CH
    CH --> OS
```

Full write-up: [`docs/design_threadcache.md`](docs/design_threadcache.md).

## When to use it

| Fits | Does not fit |
| --- | --- |
| Same-sized nodes: order/book entries, session objects, RTOS task structs | A drop-in `malloc` for arbitrary sizes |
| Many threads hitting one allocator (v2) | One `ThreadCachePool` serving 16 B and 256 B at once — use two pools, and do not alternate them on the same thread |
| `std::list` / other **node** containers via `PoolAllocator` | Growing `std::vector` past one block (`n * sizeof(T)` must fit in `block_size`) |
| Deterministic block size and alignment | Destroying the pool while `unique_ptr`s or containers still hold blocks |

## Benchmark (this machine)

2 logical CPUs, GCC 11.5 `-O3`. Details: [`docs/bench_results.md`](docs/bench_results.md).

- **64 B, 2 threads (real contention):** v1 **69.6 ns** → v2 **2.77 ns** (14 M/s → 361 M/s).
- **64 B, 8 threads (oversubscribed):** v1 **25.9 ns** → v2 **2.86 ns**. v2 CPU cost stays ~**5.3 ns** from 1–8 threads.
- **Single-thread 16–256 B:** v2 ~5.3 ns, on par with `operator new`; v1 ~7.4 ns (~29% slower). Size barely matters on this alloc+free microbench.

## API

Include [`include/memory_pool.h`](include/memory_pool.h).

| Method | Description |
| --- | --- |
| `FixedSizePool(block_size, blocks_per_chunk = 64, alignment = alignof(max_align_t))` | `block_size` ≥ `sizeof(void*)` and a multiple of `alignment`. `alignment` ≥ `max_align_t` and a power of two. |
| `void* allocate()` / `void deallocate(void*)` | One aligned block. `nullptr` free is a no-op. Debug: foreign / misaligned / double-free throw. |
| `allocate_bulk` / `deallocate_bulk` | One lock, *n* blocks — used by v2 as the central heap. |
| `stats()` / `block_size()` / `alignment()` | v1 `stats()` is a const ref; v2 returns a snapshot (`cache_hits` / `cache_misses` are TLS vs central). |
| `ThreadCachePool(..., batch_size = 32)` | Same size rules. Fast path is `thread_local`; miss fills `batch` blocks, overflow returns a batch. |
| `pool.make_unique<T>(args...)` | Placement-new in one block; `PoolDeleter` runs `~T()` then `deallocate`. Throws `std::bad_alloc` if `sizeof(T)` / `alignof(T)` do not fit. Pool must outlive the `unique_ptr`. |
| `PoolAllocator<T, Pool>` | `allocate(n)` uses **one** pool block; requires `n * sizeof(T) ≤ block_size`. `std::list` rebinds to the node type — size the pool for the **node**, not `T`. Compatibility hook, not an automatic win over `std::allocator` (see list bench in [`docs/bench_results.md`](docs/bench_results.md)). |

`PoolStats`: `alloc_count`, `free_count`, `cache_hits`, `cache_misses`, `current_bytes`, `peak_bytes`, `total_bytes_served` (cumulative; `deallocate` does not decrease it).

```cpp
#include "memory_pool.h"
#include <list>
#include <vector>

hmp::ThreadCachePool pool(128);

auto obj = pool.make_unique<int>(42);

hmp::PoolAllocator<int, hmp::ThreadCachePool> alloc(pool);
std::list<int, decltype(alloc)> nodes(alloc);   // one block per list node
nodes.push_back(1);

std::vector<int, decltype(alloc)> buf(alloc);   // all elements in one block
buf.reserve(16);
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

`peak_bytes` / `total_bytes_served` = 10000 × 64. `current_bytes` is 0 after the matching frees. `cache_misses` is 10048 because v1 grows in chunks of 64 (`ceil(10000/64) × 64`).

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## Run

```bash
./build/pool_demo      # demo + live stats
ctest --test-dir build # unit tests
./build/pool_bench     # benchmark (requires google-benchmark / libbenchmark-dev)
./examples/run_scene_demo.sh   # order book + RTOS queue: new vs pool (see docs/demo.md)
```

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

**v0.1.0.** v1 central heap + v2 `ThreadCachePool` are in place, with STL adapters and published numbers.

Style: [`.clang-format`](.clang-format) (`bash scripts/check_format.sh`). CI on `main`/`master` runs Release + ASan/UBSan + tests + demos + a benchmark smoke. See [`PLAN.md`](PLAN.md) for remaining portfolio days.

## License

MIT
