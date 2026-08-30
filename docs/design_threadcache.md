# ThreadCache + CentralHeap（v2）

v1 `FixedSizePool` 每次 `allocate`/`deallocate` 都抢同一把 `mutex`。单线程小块路径上这比 glibc tcache 慢约 40%（见 [`bench_results.md`](bench_results.md)）。v2 把热路径改成 **每线程无锁 freelist**，锁只出现在向中心堆 **批量** 补给/归还时。

## 角色

| 组件 | 类型 | 职责 |
| --- | --- | --- |
| `ThreadCache` | `thread_local`，`alignas(64)` | 本线程空闲块单链表。命中时只改本线程数据，无锁。 |
| `CentralHeap` | `FixedSizePool` | 唯一向 OS 要内存的地方；内部仍加锁。只做批量进出。 |
| `ThreadCachePool` | 对外包装 | 拥有一个 `FixedSizePool`；`allocate`/`deallocate` 先走 TLS。 |

`FixedSizePool` 继续可单独使用（v1 / 中心堆）。`ThreadCachePool` 不替换它，只包装它。

```mermaid
flowchart LR
    T1["Thread A<br/>ThreadCache"]
    T2["Thread B<br/>ThreadCache"]
    T3["Thread C<br/>ThreadCache"]
    CH["CentralHeap<br/>FixedSizePool + mutex"]
    OS["aligned_alloc / free"]

    T1 -->|"miss: 领取 batch"| CH
    T2 -->|"miss: 领取 batch"| CH
    T3 -->|"overflow: 归还 batch"| CH
    CH --> OS
```

## 为什么快路径能无锁

每个线程只碰自己的 `thread_local` 链表头和计数。线程之间不共享这份数据，因此 **不需要原子操作或锁**。`alignas(64)` 是为以后若把 cache 放进全局表时避免 false sharing；`thread_local` 本身已隔离。

跨线程释放（A 分配、B 释放）采用 **释放者本地缓存**（与 tcmalloc / jemalloc 相同）：块进 B 的 TLS，不回到 A。可能造成不均衡，靠高水位批量归还中心堆纠正。

## 分配

```mermaid
flowchart TD
    A[allocate] --> B{TLS freelist 非空?}
    B -->|是| C[pop 一块]
    C --> D[cache_hits++]
    D --> E[更新用户侧 stats]
    E --> F[返回指针]
    B -->|否| G[锁 CentralHeap]
    G --> H["allocate_bulk(batch) 一次"]
    H --> I[解锁]
    I --> J[块挂到 TLS]
    J --> K[cache_misses++]
    K --> C
```

`batch` 默认 32。一次 miss 摊销 32 次加锁，热路径随后 31 次无锁。

## 释放

```mermaid
flowchart TD
    A[deallocate p] --> N{p == nullptr?}
    N -->|是| Z[no-op]
    N -->|否| B[push 进本线程 TLS]
    B --> C[更新用户侧 stats]
    C --> D{"TLS.count > 2 × batch?"}
    D -->|否| E[结束]
    D -->|是| F[锁 CentralHeap]
    F --> G["deallocate_bulk(batch) 一次"]
    G --> H[解锁]
    H --> E
```

高水位 `2 × batch`：本地既有子弹，又不无限囤积（生产者/消费者跨线程释放时尤其重要）。

## ThreadCache 状态

```mermaid
stateDiagram-v2
    [*] --> Empty: 线程首次碰到该 pool
    Empty --> Armed: 从 CentralHeap 领取 batch
    Armed --> Armed: 无锁 pop / push
    Armed --> Empty: 子弹用尽，再次 miss
    Armed --> Armed: 超过 2×batch，归还一个 batch
    Armed --> Discarded: 换了另一个 ThreadCachePool\n或本 pool 已销毁
    Discarded --> Empty: 绑定新的 owner
```

`Discarded` 只丢掉链表头，**不遍历旧节点**：旧 pool 可能已析构，块所在 chunk 已 `free`，遍历即 UAF。

## 生命周期

- 所有工作线程退出（或至少不再 `allocate`/`deallocate`）之后，才能销毁 `ThreadCachePool`。
- 析构时：当前线程若 `tls.owner == this`，清空 TLS（不归还，chunk 马上会被 `FixedSizePool` 释放）。其他线程的 TLS 不得再被访问。
- 同一线程切换两个 `ThreadCachePool`：旧 TLS 直接丢弃。旧 pool 仍活着时，那些块在旧中心堆看来仍是「已借出」，直到旧 pool 销毁。约定：**一条线程同时只用一个 `ThreadCachePool`**。

## 统计口径

`ThreadCachePool::stats()` 是 **交给调用方的块**，不是中心堆借出量。计数写在 TLS 上，线程退出或换 pool 时才刷到共享原子，避免热路径 false sharing。

| 字段 | 含义 |
| --- | --- |
| `alloc_count` / `free_count` | 用户 `allocate` / `deallocate` 次数 |
| `current_bytes` / `peak_bytes` / `total_bytes_served` | 与 v1 相同，只计用户持有；跨线程释放时 TLS `current_bytes` 可为负，`stats()` 求和 |
| `cache_hits` | TLS 非空，未碰中心堆 |
| `cache_misses` | 向中心堆领取了一批 |

中心堆自己的 `stats()` 反映「已借给各 TLS 的块」，比用户 `current_bytes` 大，属内部实现细节。`stats()` 在其它线程仍在跑时可能少计尚未刷出的 TLS。测试在 `join` 之后读。

## 与 v1 的关系

```mermaid
flowchart TB
    subgraph public [对外]
        V1[FixedSizePool]
        V2[ThreadCachePool]
    end
    V2 -->|owns CentralHeap| V1
    V1 -->|grow chunk| OS[OS]
```

| | v1 `FixedSizePool` | v2 `ThreadCachePool` |
| --- | --- | --- |
| 热路径 | 全局锁 + 弹一块 | TLS pop，无锁 |
| 慢路径 | `grow()` 向 OS 要 chunk | 锁中心堆，一次 `batch` 块 |
| 适用 | 单线程、或当中心堆用 | 多线程争用 |

## 实现对照

| 项 | 状态 |
| --- | --- |
| `ThreadCachePool` 包装 + `FixedSizePool` 中心堆 | 本页 / 已落地 |
| TLS freelist、miss 时 `allocate_bulk` | 已落地（热路径骨架） |
| 高水位 `deallocate_bulk` + hit/miss | 已落地 |
| 多线程正确性测试、1/2/4/8 竞争基准 | 已落地（见 `docs/bench_results.md`） |
| 线程退出时把剩余 TLS **块**归还中心堆 | 未做（统计会刷回；块仍随 pool 析构释放） |
