# Scene demo（约 1 分钟可录）

切换 **非池化 (`operator new`)** / **池化 (`ThreadCachePool`)**，读 wall 时间和峰值 RSS。

## 录什么

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target order_book_sim rtos_task_queue -j
./examples/run_scene_demo.sh
```

口播顺序：编译 → 跑 `new` → 读 `throughput` / `peak_rss_kb` → 跑 `pool` → 对比。脚本两段场景合计通常不到 10 秒，够 1 分钟里讲完。

- `order_book_sim`：离散订单对象，最多 5 万笔同时存活，100 万次开/平。
- `rtos_task_queue`：定长任务节点挂就绪链表，最多 256 个 ready，50 万次 spawn/complete。

## 本机实录（2026-08-30，Rocky 9 / GCC 11.5 `-O3`）

```
========== order_book_sim  (1e6 ops, 50k live) ==========
----- mode=new -----
allocator           : operator new/delete
ops                 : 1000000
max live orders     : 50000
wall_ms             : 6.16724
throughput          : 162147139 ops/s
peak_rss_kb         : 5224

----- mode=pool (ThreadCachePool) -----
allocator           : ThreadCachePool (64 B blocks)
pool peak_bytes     : 3200000
pool cache_hits     : 523435
pool cache_misses   : 1563
ops                 : 1000000
max live orders     : 50000
wall_ms             : 5.22062
throughput          : 191548166 ops/s
peak_rss_kb         : 6812

========== rtos_task_queue (5e5 ops, 256 ready) ==========
----- mode=new -----
allocator           : operator new/delete
ops                 : 500000
max ready tasks     : 256
wall_ms             : 1.84194
throughput          : 271453072 ops/s
peak_rss_kb         : 3584

----- mode=pool (ThreadCachePool) -----
allocator           : ThreadCachePool (32 B blocks)
pool peak_bytes     : 8192
ops                 : 500000
max ready tasks     : 256
wall_ms             : 1.40696
throughput          : 355375372 ops/s
peak_rss_kb         : 3584
```

订单路径：池化约 **+18% 吞吐**（162M → 192M ops/s）。峰值 RSS 池化更高（6812 vs 5224 KB）——块按 64 B 对齐且 chunk 不还给 OS，`pool peak_bytes` 3.2 MB = 5 万笔 × 64 B。RTOS 路径吞吐约 **+31%**，256 个节点 RSS 看不出差别。

单独跑：

```bash
./build/order_book_sim --mode new
./build/order_book_sim --mode pool
./build/rtos_task_queue --mode new
./build/rtos_task_queue --mode pool
```
