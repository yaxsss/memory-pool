# Benchmark results

> **目标叙事（已用本机数据填数）：**  
> 在 **64 字节**块、**8 并发**下，ThreadCache（v2）将 alloc+free 从 **25.9 ns**（v1 全局锁）降到 **2.86 ns**。  
> 本机只有 **2 个逻辑 CPU**，有效争用看 2 线程：v1 **69.6 ns** → v2 **2.77 ns**（吞吐 14.4 M/s → 361 M/s）。

## Reproduce

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target pool_bench -j
./build/pool_bench --benchmark_min_time=0.5s
```

Harness: [`benchmark/bench_memory_pool.cpp`](../benchmark/bench_memory_pool.cpp)。

- 单线程：`allocate` 后立刻 `deallocate`，扫 16–256 B（`operator new` / v1 / v2）。
- 竞争：64 B，`Threads(1/2/4/8)` + `UseRealTime`，同一把池上 v1 vs v2。

## Environment (2026-08-30)

| | |
| --- | --- |
| OS | Rocky Linux 9, Linux 5.14 x86_64 |
| Compiler | GCC 11.5.0, `-O3` (CMake `Release`) |
| Library | google-benchmark 1.8.5 |
| CPU | **2** logical CPUs @ ~3.9 GHz (Intel Core Ultra 7 265K) |

4 / 8 线程是过订阅；2 线程才是这台机器上的真争用。

## 单线程 16–256 B：`new` / v1 / v2

同一轮 `alloc+free` 热路径，**CPU ns/op**。v1→v2 提升% = `(v1 − v2) / v1 × 100`。

| size (B) | new | v1 | v2 | v1→v2 |
| ---: | ---: | ---: | ---: | ---: |
| 16 | 5.19 | 7.44 | 5.32 | +28% |
| 32 | 5.23 | 7.44 | 5.29 | +29% |
| 64 | 5.22 | 7.41 | 5.27 | +29% |
| 128 | 5.30 | 7.43 | 5.26 | +29% |
| 256 | 5.20 | 7.40 | 5.26 | +29% |

三条线几乎都不随 size 变：瓶颈是同步和指针操作，不是拷了多少字节。v1 输在每趟 `mutex`；v2 热路径无锁，和 glibc tcache（`new`）同一量级，比 v1 稳快约 29%。v2 相对 `new` 在误差范围内（±2%），单线程不是它的主场。

## v1 vs v2（64 B，1/2/4/8 线程）

Time 列为 Google Benchmark **real time ns/op**（`UseRealTime`）。CPU 列为所有线程 CPU 之和摊到每次迭代。吞吐为 `items_per_second`。

| threads | v1 ns/op (real) | v2 ns/op (real) | v1 M/s | v2 M/s | v2 CPU ns/op |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 7.41 | 5.32 | 135 | 188 | 5.28 |
| 2 | 69.6 | 2.77 | 14.4 | 361 | 5.36 |
| 4 | 46.3 | 2.64 | 21.6 | 379 | 5.30 |
| 8 | 25.9 | 2.86 | 38.6 | 350 | 5.33 |

```mermaid
xychart-beta
    title "alloc+free throughput (Mops/s), 64-byte blocks"
    x-axis [1, 2, 4, 8]
    y-axis "Mops/s" 0 --> 400
    line [135, 14, 22, 39]
    line [188, 361, 379, 350]
```

上线 v1，下线 v2。

**怎么读这条曲线**

- **v2 CPU ns/op 几乎一条平线（~5.3 ns）**：热路径只碰 `thread_local` freelist，不加锁、不打共享原子。
- **v1 从 1→2 线程崩溃**：7.41 ns → 69.6 ns，吞吐 135 → 14 M/s。两线程抢同一把 `mutex`，符合「争用下线性恶化」的前半段。
- **v2 1→2 线程吞吐接近翻倍**（188 → 361 M/s），然后被 2 核封顶；4/8 过订阅，吞吐不再涨。
- **不要单独读 v1 在 4/8 上变小的 real ns/op**：过订阅时 GB 用更多线程的迭代去除墙钟，数字会「看起来更快」，吞吐仍远低于单线程 v1，更远低于 v2。

原始输出：

```
BM_V1_ContendedAllocFree/real_time/threads:1       7.41 ns         7.38 ns     93767425 items_per_second=134.939M/s
BM_V1_ContendedAllocFree/real_time/threads:2       69.6 ns          125 ns      9921750 items_per_second=14.3744M/s
BM_V1_ContendedAllocFree/real_time/threads:4       46.3 ns         83.0 ns     15605016 items_per_second=21.5757M/s
BM_V1_ContendedAllocFree/real_time/threads:8       25.9 ns         34.1 ns     29194104 items_per_second=38.6341M/s
BM_V2_ContendedAllocFree/real_time/threads:1       5.32 ns         5.28 ns    129672717 items_per_second=188.078M/s
BM_V2_ContendedAllocFree/real_time/threads:2       2.77 ns         5.36 ns    258318148 items_per_second=360.752M/s
BM_V2_ContendedAllocFree/real_time/threads:4       2.64 ns         5.30 ns    325137712 items_per_second=378.688M/s
BM_V2_ContendedAllocFree/real_time/threads:8       2.86 ns         5.33 ns    278251088 items_per_second=349.812M/s
```

## How to read this

| 场景 | 结论 |
| --- | --- |
| 单线程立刻释放、16–256 B | v1 ~7.4 ns；v2 ~5.3 ns（比 v1 快 ~29%，与 `new` 持平）；与块大小无关 |
| 2 线程抢同一分配器 | v1 锁争用；v2 TLS 几乎不减速（CPU ns 持平，吞吐翻倍） |
| 4/8 线程 / 2 核 | 过订阅；比的是吞吐封顶，不是「8 核线性」 |
| 跨线程释放过多 | TLS 超过 `2 × batch` 会 `deallocate_bulk` 回中心堆 |

对外一句话优先用：**64 字节、2 线程真争用，v1 69.6 ns → v2 2.77 ns**。需要贴 PLAN 句式时用 8 并发 25.9 ns → 2.86 ns，并注明 2 核过订阅。
