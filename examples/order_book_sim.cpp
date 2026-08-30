// 订单对象离散分配：operator new vs ThreadCachePool。
// 用法：order_book_sim --mode new|pool [--ops N] [--live M]
#include "memory_pool.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace {

struct Order {
    std::uint64_t id;
    std::uint32_t price;
    std::uint32_t qty;
    std::uint8_t  side;
};

long peak_rss_kb() {
#ifdef _WIN32
    return -1;
#else
    rusage u{};
    getrusage(RUSAGE_SELF, &u);
    return u.ru_maxrss;
#endif
}

struct Args {
    std::string mode{"pool"};
    int ops{1'000'000};
    int max_live{50'000};
};

Args parse(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string k = argv[i];
        auto next = [&]() -> const char* {
            if (i + 1 >= argc) {
                std::cerr << "missing value after " << k << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if (k == "--mode") {
            a.mode = next();
        } else if (k == "--ops") {
            a.ops = std::atoi(next());
        } else if (k == "--live") {
            a.max_live = std::atoi(next());
        } else if (k == "-h" || k == "--help") {
            std::cout << "order_book_sim --mode new|pool [--ops N] [--live M]\n";
            std::exit(0);
        }
    }
    return a;
}

Order make_order(std::uint64_t id) {
    return Order{id, static_cast<std::uint32_t>(10'000 + id % 500),
                 static_cast<std::uint32_t>(1 + id % 100),
                 static_cast<std::uint8_t>(id & 1)};
}

template<class Alloc, class Free>
void run_churn(int ops, int max_live, Alloc&& alloc, Free&& free_fn) {
    std::vector<Order*> live;
    live.reserve(static_cast<std::size_t>(max_live));
    std::uint64_t next_id = 1;
    for (int i = 0; i < ops; ++i) {
        const bool spawn = live.empty() ||
                           (static_cast<int>(live.size()) < max_live && (i % 10) < 7);
        if (spawn) {
            live.push_back(alloc(make_order(next_id++)));
        } else {
            const auto idx = static_cast<std::size_t>(i) % live.size();
            free_fn(live[idx]);
            live[idx] = live.back();
            live.pop_back();
        }
    }
    for (Order* o : live) {
        free_fn(o);
    }
}

} // namespace

int main(int argc, char** argv) {
    const Args args = parse(argc, argv);
    if (args.mode != "new" && args.mode != "pool") {
        std::cerr << "--mode must be new or pool\n";
        return 2;
    }

    const auto t0 = std::chrono::steady_clock::now();
    if (args.mode == "new") {
        run_churn(
            args.ops, args.max_live,
            [](const Order& src) { return new Order(src); },
            [](Order* p) { delete p; });
    } else {
        hmp::ThreadCachePool pool(sizeof(Order) < 64 ? 64 : sizeof(Order));
        run_churn(
            args.ops, args.max_live,
            [&](const Order& src) {
                auto* p = static_cast<Order*>(pool.allocate());
                ::new (p) Order(src);
                return p;
            },
            [&](Order* p) {
                p->~Order();
                pool.deallocate(p);
            });
        const auto st = pool.stats();
        std::cout << "allocator           : ThreadCachePool (" << pool.block_size() << " B blocks)\n";
        std::cout << "pool peak_bytes     : " << st.peak_bytes << "\n";
        std::cout << "pool cache_hits     : " << st.cache_hits << "\n";
        std::cout << "pool cache_misses   : " << st.cache_misses << "\n";
    }

    const auto ms = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    const double ops_per_s = args.ops / (ms / 1000.0);

    if (args.mode == "new") {
        std::cout << "allocator           : operator new/delete\n";
    }
    std::cout << "ops                 : " << args.ops << "\n";
    std::cout << "max live orders     : " << args.max_live << "\n";
    std::cout << "wall_ms             : " << ms << "\n";
    std::cout << "throughput          : " << static_cast<long>(ops_per_s) << " ops/s\n";
    std::cout << "peak_rss_kb         : " << peak_rss_kb() << "\n";
    return 0;
}
