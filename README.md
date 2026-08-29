# highperf_memory_pool

> High-performance, thread-friendly fixed-size memory pool for C++20 — built as a portfolio piece for freelance C++ engagements (quant / embedded / low-latency).

A `FixedSizePool` allocator that serves fixed-size, aligned blocks from chunked batches, with:
- **O(1)** allocation/deallocation in the common path
- Configurable block size, blocks-per-chunk and alignment
- Built-in **statistics** (alloc/free count, cache hits/misses, current bytes)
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

## Status

Iteration v1 (single-threaded freelist + global lock) is in place. See [`PLAN.md`](PLAN.md) for the 14-day roadmap to a thread-cached, benchmark-backed portfolio-ready allocator.

## License

MIT
