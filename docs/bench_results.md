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
- `std::list`：每线程同时持有多张 list（各 32 个节点一直占着），热路径对每张 `push_back`+`pop_front`。默认分配器 vs `PoolAllocator`+v1/v2（128 B 块）。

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

## `std::list`：默认分配器 vs `PoolAllocator`

每线程**同时持有** 4/8/16 张 `list<int>`（每张先填 32 个节点，一直占着）。计时圈对每张 `push_back` + `pop_front`。块 128 B。吞吐 = 节点 churn / 秒。v1/v2 多线程仍 **共享一把池**。

### 单线程（Arg = 同时持有的 list 张数）

| lists | `std::allocator` | v1 + PoolAlloc | v2 + PoolAlloc |
| ---: | ---: | ---: | ---: |
| 4 | 33.4 ns / 120 M/s | 38.8 ns / 103 M/s | **22.3 ns / 184 M/s** |
| 8 | 72.0 ns / 112 M/s | 82.6 ns / 97 M/s | **42.8 ns / 188 M/s** |
| 16 | 138 ns / 117 M/s | 158 ns / 102 M/s | **85.4 ns / 188 M/s** |

节点常驻时 v2 热路径几乎全是 TLS 命中，单线程就比 `std` 高约 60%。v1 每趟加锁，略慢于标准库。

### 8 张 list × 32 节点，1/2/4/8 线程

| threads | std M/s | v1 M/s | v2 M/s |
| ---: | ---: | ---: | ---: |
| 1 | 114 | 39 | **184** |
| 2 | 227 | 9.8 | **368** |
| 4 | 243 | 18 | **342** |
| 8 | 245 | 35 | **379** |

1→2 线程 v2 吞吐接近翻倍（184→368），与 2 核一致；`std` 也翻倍（114→227）但绝对值更低。v1 两线程锁争用掉到 9.8 M/s。

上一版「每轮新建一张 list → push 256 → clear」会把 v2 打进反复 fill/spill，不能代表「一线程同时盛多张 list」。

```
BM_List_StdAlloc/4                            33.4 ns         33.3 ns     20815183 items_per_second=120.096M/s
BM_List_StdAlloc/8                            72.0 ns         71.5 ns      9849109 items_per_second=111.847M/s
BM_List_StdAlloc/16                            138 ns          137 ns      5163947 items_per_second=116.817M/s
BM_List_V1Alloc/4                             38.8 ns         38.7 ns     18134527 items_per_second=103.432M/s
BM_List_V1Alloc/8                             82.6 ns         82.1 ns      8562574 items_per_second=97.419M/s
BM_List_V1Alloc/16                             158 ns          158 ns      4476457 items_per_second=101.518M/s
BM_List_V2Alloc/4                             22.3 ns         21.7 ns     32252473 items_per_second=184.134M/s
BM_List_V2Alloc/8                             42.8 ns         42.6 ns     16344654 items_per_second=187.784M/s
BM_List_V2Alloc/16                            85.4 ns         85.1 ns      8185027 items_per_second=188.12M/s
BM_List_StdAlloc_MT/real_time/threads:1       70.1 ns         69.9 ns     10020321 items_per_second=114.044M/s
BM_List_StdAlloc_MT/real_time/threads:2       35.2 ns         68.0 ns     20098720 items_per_second=227.16M/s
BM_List_StdAlloc_MT/real_time/threads:4       33.0 ns         66.5 ns     16355936 items_per_second=242.552M/s
BM_List_StdAlloc_MT/real_time/threads:8       32.6 ns         66.1 ns     22994736 items_per_second=245.357M/s
BM_List_V1Alloc_MT/real_time/threads:1         203 ns          201 ns      3492600 items_per_second=39.4397M/s
BM_List_V1Alloc_MT/real_time/threads:2         815 ns         1535 ns       870352 items_per_second=9.81708M/s
BM_List_V1Alloc_MT/real_time/threads:4         442 ns          740 ns      1145564 items_per_second=18.0868M/s
BM_List_V1Alloc_MT/real_time/threads:8         226 ns          294 ns      2853048 items_per_second=35.4121M/s
BM_List_V2Alloc_MT/real_time/threads:1        43.4 ns         43.0 ns     16012207 items_per_second=184.259M/s
BM_List_V2Alloc_MT/real_time/threads:2        21.7 ns         43.2 ns     31891074 items_per_second=368.274M/s
BM_List_V2Alloc_MT/real_time/threads:4        23.4 ns         43.0 ns     39462936 items_per_second=342.241M/s
BM_List_V2Alloc_MT/real_time/threads:8        21.1 ns         44.5 ns     38906720 items_per_second=378.583M/s
```

## How to read this

| 场景 | 结论 |
| --- | --- |
| 单线程立刻释放、16–256 B | v1 ~7.4 ns；v2 ~5.3 ns（比 v1 快 ~29%，与 `new` 持平）；与块大小无关 |
| 2 线程抢同一分配器 | v1 锁争用；v2 TLS 几乎不减速（CPU ns 持平，吞吐翻倍） |
| 4/8 线程 / 2 核 | 过订阅；比的是吞吐封顶，不是「8 核线性」 |
| 跨线程释放过多 | TLS 超过 `2 × batch` 会 `deallocate_bulk` 回中心堆 |
| `std::list` + Allocator（每线程多张 list 常驻） | 单线程 v2 ~188 M/s vs `std` ~117；2 线程 v2 368 vs `std` 227 vs v1 9.8。热路径 TLS 命中，不再每轮建毁一张大 list |

对外一句话优先用：**64 字节、2 线程真争用，v1 69.6 ns → v2 2.77 ns**。需要贴 PLAN 句式时用 8 并发 25.9 ns → 2.86 ns，并注明 2 核过订阅。
