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
