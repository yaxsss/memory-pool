# highperf_memory_pool v0.1.0

C++20 固定大小内存池首个对外版本：中心堆 `FixedSizePool`（v1）+ 线程本地缓存 `ThreadCachePool`（v2）。

## 这份 Release 附带的材料

- [README.md](https://github.com/yaxsss/memory-pool/blob/v0.1.0/README.md) — API、适用场景、构建与 sanitizer
- [docs/bench_results.md](https://github.com/yaxsss/memory-pool/blob/v0.1.0/docs/bench_results.md) — 本机量化数字（v1 / v2 / `operator new` / `std::list`）

附件里也放了这两份文件，方便离线阅读。

## 本机数字（2 逻辑 CPU，GCC 11.5 `-O3`）

- **64 B，2 线程（真争用）：** v1 **69.6 ns** → v2 **2.77 ns**（约 14 M/s → 361 M/s）
- **64 B，8 线程（过订阅）：** v1 **25.9 ns** → v2 **2.86 ns**；v2 CPU 成本约 **5.3 ns** 且几乎不随线程数涨
- **单线程 16–256 B：** v2 约 5.3 ns，与 `operator new` 同一量级；v1 约 7.4 ns

## 质量门

Push / PR 上 GitHub Actions 会跑：

- Release 构建 + Catch2 + `pool_demo` + 场景 demo 冒烟 + Google Benchmark 冒烟
- Clang ASan + UBSan + 测试
- `clang-format --dry-run --Werror`
