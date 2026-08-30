# PLAN.md — High-Performance Memory Pool: 14-Day Product + Learning Plan

> 目标：把一个可编译、有测试、有 benchmark、有 CI 的 C++20 内存池做成**能挂上 Upwork / GitHub 的 portfolio 产品**，
> 用"量化数字 + 视频演示"建立海外 C++ 自由职业信任，匹配量化/嵌入式/低延迟方向。
> 前置：C++ 基础；构建工具 cmake + g++/clang++；git。每日投入建议 2~4 小时。

## 产品定位（一句话）

> "A C++20 fixed-size memory pool with thread-local cache and alignment control, for latency-sensitive services and embedded runtimes."

Profile 标题建议：`C++ Performance Engineer · Custom Allocators · Low-Latency & Embedded · Modern C++20`

---

## Day 1 — 环境 & 冷启动（今天）

- [x] 初始化工程：`CMakeLists.txt`(C++20)、`include/` `src/` `tests/` `examples/` `benchmark/` `.github/workflows/`
- [x] 提交首个 commit：`feat: bootstrap C++20 memory pool skeleton`
- [x] 本地编译通过：`cmake -S . -B build && cmake --build build -j`
- [x] 跑通 `./build/pool_demo` 与 `ctest --test-dir build`
- [x] 注册/确认 GitHub 账号，新建仓库 `highperf_memory_pool`，推送当前工程
- 学习点：理解 `aligned_alloc`、freelist 单链表、RAII 析构释放 chunks

## Day 2 — 让 v1 正确 + 安全

- [x] 为 `deallocate` 增加"指针是否属于本池"的调试校验（debug 模式下记录 chunk 区间）
- [x] 用 AddressSanitizer / UndefinedBehaviorSanizer 跑测试：`-DENABLE_SANITIZERS=ON`（见 README Sanitizers 小节；CI `sanitizer` job）
- [x] 在 `PLAN.md` 记录一次 ASan 输出截图/日志（portfolio 证据）
- 学习点：sanitizer 是 C++ freelance 信任锚，客户看到你能用 ASan 即加分

### Day 2 证据 — ASan + UBSan（2026-08-30，Rocky Linux 9 / GCC 11.5）

配置：`cmake -S . -B build-asan -DCMAKE_BUILD_TYPE=Debug -DENABLE_SANITIZERS=ON`

编译选项（`memPool`）：`-g -std=c++20 -fsanitize=address,undefined -fno-omit-frame-pointer`

`pool_tests` 运行时链接：`libasan.so.6` + `libubsan.so.1`

```
$ ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
  ./build-asan/pool_tests

Randomness seeded to: 929893931
===============================================================================
All tests passed (9 assertions in 5 test cases)
```

```
$ ctest --test-dir build-asan --output-on-failure
1/5 Test #1: FixedSizePool basic alloc/free ..................   Passed
2/5 Test #2: FixedSizePool alignment .........................   Passed
3/5 Test #3: FixedSizePool rejects foreign pointer ...........   Passed
4/5 Test #4: FixedSizePool rejects misaligned pool pointer ...   Passed
5/5 Test #5: FixedSizePool rejects double free ...............   Passed
100% tests passed, 0 tests failed out of 5
```

干净通过：无 heap-use-after-free / leak / 未定义行为报告。RHEL 系需额外安装 `libasan` + `libubsan`（GCC 自带的 `.so` 只是 linker script）。CI `sanitizer` job 用 Clang 做同样的 ASan+UBSan 门禁。

## Day 3 — 统计 & 对齐打磨

- [x] 完善 `PoolStats`：增加 `peak_bytes`、`total_bytes_served`
- [x] 写测试：对齐保证（`uintptr_t % alignment == 0`）、block_size 向上取整
- [x] README 加"API 速览 + 示例输出"
- 交付物：一个能演示"分配 1 万次 → 输出统计"的 demo 录像脚本（准备 Day 4 录）

## Day 4 — 第一次录像（信任资产）

- [x] 用 Loom/OBS 录 2~3 分钟：编译 → 跑 demo → 读 stats → 改 block_size 再跑
- [x] 把视频链接/截图放入仓库 `docs/demo.md`
- 学习点：视频自我介绍+演示，是 Upwork 转化率最高的信任资产之一

## Day 5 — Benchmark 出数字（portfolio 核心）

- [x] 安装 google-benchmark，跑 `pool_bench`，记录 pool vs `operator new` 在各 size 的耗时
- [x] 把结果整理成 `docs/bench_results.md`（表格：size / new ns/op / pool ns/op / 提升%）
- [x] 目标叙事："在 X 字节块、Y 并发下，pool 将分配延迟从 A 降到 B"
- 学习点：benchmark 数字是 C++ 客户最买账的"硬证据"

### Day 5 证据 — `pool_bench`（2026-08-30）

环境：Rocky Linux 9 / GCC 11.5 `-O3` / google-benchmark 1.8.5 / 2× CPU（约 3.9 GHz）。  
命令：`./build/pool_bench --benchmark_min_time=0.5s`（单线程 alloc+free 热路径）。

| size | `operator new` (CPU ns/op) | pool (CPU ns/op) | pool / new |
| ---: | ---: | ---: | ---: |
| 16 | 5.21 | 7.41 | 1.42× |
| 32 | 5.19 | 7.37 | 1.42× |
| 64 | 5.38 | 7.39 | 1.37× |
| 128 | 5.21 | 7.38 | 1.42× |
| 256 | 5.24 | 7.35 | 1.40× |

原始输出：

```
BM_DefaultAllocFree/16        5.27 ns         5.21 ns    131217212
BM_DefaultAllocFree/32        5.26 ns         5.19 ns    135000211
BM_DefaultAllocFree/64        5.67 ns         5.38 ns    134469410
BM_DefaultAllocFree/128       5.27 ns         5.21 ns    133779407
BM_DefaultAllocFree/256       5.40 ns         5.24 ns    133497645
BM_PoolAllocFree/16           7.45 ns         7.41 ns     94091281
BM_PoolAllocFree/32           7.41 ns         7.37 ns     95419720
BM_PoolAllocFree/64           7.43 ns         7.39 ns     94715686
BM_PoolAllocFree/128          7.41 ns         7.38 ns     94944496
BM_PoolAllocFree/256          7.39 ns         7.35 ns     94673957
```

整理稿：[`docs/bench_results.md`](docs/bench_results.md)。

- **当前事实（v1，1 并发）：** 在 64 字节块、1 并发下，v1 将 alloc+free 从 5.38 ns 变为 7.39 ns（−37%）。
- **目标叙事（v2，Day 8 已填）：** 在 64 字节块、8 并发下，pool 将分配延迟从 25.9 ns（v1）降到 2.86 ns（v2）。2 核真争用：69.6 ns → 2.77 ns。



## Day 6 — ThreadCache 设计（v2 开始）

- [x] 设计：`ThreadCache`（TLS freelist，无锁快速路径）+ `CentralHeap`（加锁补给）
- [x] 写设计文档 `docs/design_threadcache.md`：状态图/流程图（可用 mermaid）
- [x] 新增接口 `ThreadCachePool` 包装，保持 `FixedSizePool` 作为中心堆
- 学习点：TLS、无锁 freelist、false sharing（缓存行对齐 `alignas(64)`）

## Day 7 — ThreadCache 实现（上）

- [x] 实现每线程 freelist（C++20 `thread_local`），快路径无锁
- [x] 当本地空闲不足时，向 CentralHeap 批量领取（batch = 16/32 块）
- [x] 写测试：多线程分配/释放正确性（std::thread × N）

## Day 8 — ThreadCache 实现（下）+ 竞争基准

- [x] 实现批量归还 CentralHeap，统计 cache_hits / cache_misses
- [x] 新增 benchmark：1/2/4/8 线程并发分配，对比 v1(全局锁) vs v2(ThreadCache)
- [x] 记录"线程数↑ 时 v2 延迟几乎不变，v1 线性恶化"的曲线数据
- 学习点：perf / `std::atomic`、避免 false sharing、批量转移降低锁次数

### Day 8 证据 — 竞争曲线（2026-08-30，2 逻辑 CPU）

64 B alloc+free，`UseRealTime`。v2 热路径只写 TLS（命中/统计不再打共享原子）。完整表与图：[`docs/bench_results.md`](docs/bench_results.md)。

| threads | v1 real ns/op | v2 real ns/op | v1 M/s | v2 M/s | v2 CPU ns/op |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 7.41 | 5.32 | 135 | 188 | 5.28 |
| 2 | 69.6 | 2.77 | 14.4 | 361 | 5.36 |
| 4 | 46.3 | 2.64 | 21.6 | 379 | 5.30 |
| 8 | 25.9 | 2.86 | 38.6 | 350 | 5.33 |

v2 的 CPU ns/op 在 1–8 线程保持 ~5.3 ns；v1 在 2 线程（本机满核争用）从 7.41 ns 恶化到 69.6 ns。4/8 为过订阅，v1 的 real ns/op 会被 GB 摊薄，看吞吐更准。


## Day 9 — 打磨 API + 文档

- [x] 提供 `unique_ptr` 风格接口：`pool.make_unique<T>()` / 自定义 deleter
- [x] 增加 `Allocator` 适配器，使其可接入 `std::vector`/`std::list`（演示 STL 兼容）
- [x] 完善 README：设计图、API 表、benchmark 结论、使用场景

## Day 10 — 真实场景 demo（对标客户需求）

- [x] 做一个 `examples/order_book_sim.cpp`：用内存池给订单对象分配，对比默认 new 的吞吐/峰值 RSS
- [x] 或 `examples/rtos_task_queue.cpp`：模拟 RTOS 任务节点池化分配（嵌入式方向）
- [x] 录 1 分钟演示：切换池化/非池化，读出耗时与内存差

脚本 [`examples/run_scene_demo.sh`](examples/run_scene_demo.sh)，口播稿和本机数字见 [`docs/demo.md`](docs/demo.md)。订单 1e6 ops：new 162 M/s / 5224 KB RSS → pool 192 M/s / 6812 KB；RTOS 5e5 ops：271 M/s → 355 M/s。

## Day 11 — 质量门 + CI 加固

- [x] GitHub Actions：Release 构建 + ASan/UBSan 构建 + 测试 + demo + benchmark 冒烟
- [x] 加 `clang-format` 配置（`.clang-format`），统一风格
- [x] 发一个 GitHub Release（v0.1.0），附 README + bench_results

CI：`.github/workflows/ci.yml`（`main`/`master`）跑 format、Release 构建、Catch2、`pool_demo`、场景 demo 冒烟、`pool_bench` 过滤冒烟；独立 job 用 Clang ASan+UBSan。打 `v*` tag 由 `.github/workflows/release.yml` 发 Release，附件为 README + `docs/bench_results.md`。本地检查：`bash scripts/check_format.sh`（`fix` 可就地改）。

## Day 12 — Upwork Profile & 提案素材

- [ ] 用本仓库链接 + demo 视频 + bench 数字，写一份 C++ 自由职业 Upwork Profile（另存 `docs/upwork_profile.md`）
- [ ] 准备 3 条投标模板（性能优化 / 嵌入式内存 / 量化周边），模板中引用本项目的数字
- 学习点：提案"先给诊断+数字"，而非"请雇我"

## Day 13 — 投第一批单 + 复盘

- [ ] Upwork 投 8~10 个 C++ 小单（bug 修复 / CMake+sanitizer / 性能 profile），每条提案带本项目链接
- [ ] 国内并行：程序员客栈/电鸭发一条服务页（C++ 性能优化 + 内存池案例）
- [ ] 记录反馈，迭代提案

## Day 14 — 复盘 & 下一步

- [ ] 整理 `docs/retro.md`：完成项/卡点/数字（stars? clone? 客户回复?）
- [ ] 决定下一步深耕：量化低延迟 / 嵌入式 RTOS / 游戏引擎（按市场反馈选一个）
- [ ] 若已拿到首个单：交付 diff+报告，换第一个 JSS 5 星

---

## 验收（Day 14 应达成）

- [ ] GitHub 仓库公开，README 完整，CI 绿，有 Release
- [ ] 至少 1 个 benchmark 数据表 + 1 个演示视频
- [ ] 代码通过 ASan/UBSan
- [ ] ThreadCache v2 可用，多线程 benchmark 数字优于 v1
- [ ] Upwork Profile 上线 + 已投首批单

## 参考 & 学习资源

- ISO C++20；`aligned_alloc`；`thread_local`；`std::hardware_destructive_interference_size`
- Google Benchmark；Catch2 v3；AddressSanitizer/UBsan
- 推荐视频（练技术英语 shadowing）：Fireship / Traversy Media / CppCon talks

## 建议 commit 节奏

每次小功能/修复一个 commit，信息用 `feat:` / `fix:` / `docs:` / `bench:` 前缀，保持历史干净——
海外客户看 commit 历史也是在评估你的工程素养。
