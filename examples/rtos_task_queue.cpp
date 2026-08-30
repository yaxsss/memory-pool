// 嵌入式风格：就绪队列上的定长任务节点，operator new vs ThreadCachePool。
// 用法：rtos_task_queue --mode new|pool [--ops N] [--live M]
#include "memory_pool.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace {

struct Task {
    std::uint32_t id;
    std::uint8_t  prio;
    Task*         next;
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
    int         ops{500'000};
    int         max_live{256};
};

Args parse(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        const std::string k    = argv[i];
        auto              next = [&]() -> const char* {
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
            std::cout << "rtos_task_queue --mode new|pool [--ops N] [--live M]\n";
            std::exit(0);
        }
    }
    return a;
}

template<class Alloc, class Free>
void run_ready_queue(int ops, int max_live, Alloc&& alloc, Free&& free_fn) {
    Task*         head    = nullptr;
    int           live    = 0;
    std::uint32_t next_id = 1;
    for (int i = 0; i < ops; ++i) {
        const bool spawn = live == 0 || (live < max_live && (i % 5) != 0);
        if (spawn) {
            Task* t = alloc();
            t->id   = next_id++;
            t->prio = static_cast<std::uint8_t>(t->id % 8);
            t->next = head;
            head    = t;
            ++live;
        } else {
            Task* t = head;
            head    = head->next;
            --live;
            free_fn(t);
        }
    }
    while (head) {
        Task* t = head;
        head    = head->next;
        free_fn(t);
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
        run_ready_queue(
            args.ops, args.max_live, [] { return new Task{}; }, [](Task* t) { delete t; });
        std::cout << "allocator           : operator new/delete\n";
    } else {
        hmp::ThreadCachePool pool(sizeof(Task) < 32 ? 32 : sizeof(Task));
        run_ready_queue(
            args.ops, args.max_live,
            [&] {
                auto* t = static_cast<Task*>(pool.allocate());
                ::new (t) Task{};
                return t;
            },
            [&](Task* t) {
                t->~Task();
                pool.deallocate(t);
            });
        std::cout << "allocator           : ThreadCachePool (" << pool.block_size()
                  << " B blocks)\n";
        std::cout << "pool peak_bytes     : " << pool.stats().peak_bytes << "\n";
    }

    const auto ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::cout << "ops                 : " << args.ops << "\n";
    std::cout << "max ready tasks     : " << args.max_live << "\n";
    std::cout << "wall_ms             : " << ms << "\n";
    std::cout << "throughput          : " << static_cast<long>(args.ops / (ms / 1000.0))
              << " ops/s\n";
    std::cout << "peak_rss_kb         : " << peak_rss_kb() << "\n";
    return 0;
}
