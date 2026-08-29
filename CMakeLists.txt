cmake_minimum_required(VERSION 3.16)
project(highperf_memory_pool LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

# 主库：内存池
add_library(memPool
    src/memory_pool.cpp
)
target_include_directories(memPool PUBLIC include)

# 示例：演示分配/释放
add_executable(pool_demo examples/demo.cpp)
target_link_libraries(pool_demo PRIVATE memPool)

# 单元测试（使用 Catch2 单头，若未安装则 fetch）
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2
)
FetchContent_MakeAvailable(Catch2)

add_executable(pool_tests tests/test_memory_pool.cpp)
target_link_libraries(pool_tests PRIVATE memPool Catch2::Catch2WithMain)
include(Catch)
add_test(NAME pool_tests COMMAND pool_tests)

# Google Benchmark（可选，find_package 失败则跳过）
find_package(benchmark QUIET)
if(benchmark_FOUND)
    add_executable(pool_bench benchmark/bench_memory_pool.cpp)
    target_link_libraries(pool_bench PRIVATE memPool benchmark::benchmark)
else()
    message(STATUS "google-benchmark not found, skipping pool_bench (install via apt/pacman/brew)")
endif()
