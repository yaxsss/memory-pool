# 定长池：一层核心，两种取用方式

`FixedSizePool` 是完整的非线程安全定长池：向 OS 要 chunk、切块、freelist、`grow` / `reserve`、stats、debug 归属检查。  
`LockedPool` 和 `ThreadCachePool` **包含** 一个 `FixedSizePool`，只负责怎么拿到它、要不要加锁。分配逻辑不再写第二遍。

| 类型 | 角色 |
| --- | --- |
| `FixedSizePool` | 单线程定长池。公开构造。 |
| `LockedPool` | `mutex` + `FixedSizePool`。多次调用加锁后转发。多线程共享同一把池时用这个。 |
| `ThreadCachePool` | 本线程一份 `FixedSizePool`。`get(bytes)` / `get_for<T>()` 从本线程表取出。不要把引用交给别的线程。 |

```cpp
auto& p = hmp::ThreadCachePool::get(20);  // 64 位抬到 24；get(21) 同一把
p.reserve(4096);
void* a = p.allocate();
p.deallocate(a);
auto& p40 = hmp::ThreadCachePool::get_for<SomeType>();
```

`get()` 查的是**本线程**的尺寸表。同一线程同一档返回同一对象；另一线程的 `get(32)` 是另一把池。块必须还给**同一把**池。

```mermaid
flowchart TB
    subgraph core [FixedSizePool]
        FL[chunks + freelist + grow + stats]
        FL --> OS[aligned_alloc]
    end
    subgraph v1 [LockedPool]
        M1[mutex]
        M1 --> core
    end
    subgraph v2 [ThreadCachePool]
        GET["thread_local get / get_for"]
        GET --> core
    end
```

## 为什么不在 ThreadCachePool 里再做一套 TLS freelist

`FixedSizePool` 已经有 freelist、stats、`owns`。再搞 `Cache`、atomic 计数、`batch` / `slot` / `mutex` 是把同一件事写两遍。

- 要无锁、按线程隔离：每线程 `get()` 自己的 `FixedSizePool`。
- 要多线程共用一块内存：`LockedPool`。

## 对照

| | `FixedSizePool` | `LockedPool` | `ThreadCachePool` |
| --- | --- | --- | --- |
| 怎么拿到 | 直接构造 | 直接构造 | `get(bytes)` / `get_for<T>()` |
| 核心 | 自己 | 包含 `FixedSizePool` | 包含 `FixedSizePool` |
| 同步 | 无 | 全程一把锁 | 无（每线程一份） |
| 多尺寸 | 多个对象 | 多个对象 | 同一线程上多次 `get` 不同档 |
| 适用 | 单线程 | 多线程共享 | 每线程自己用 |
