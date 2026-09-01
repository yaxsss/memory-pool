cmake_minimum_required(VERSION 3.16)
project(highperf_memory_pool LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(CTest)

option(ENABLE_SANITIZERS "Build with AddressSanitizer (+ UBSan on Clang/GCC)" OFF)

if(ENABLE_SANITIZERS)
    include(cmake/Sanitizers.cmake)
    hmp_enable_sanitizers()
    if(NOT MSVC AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        message(WARNING "Sanitizer builds work best with -DCMAKE_BUILD_TYPE=Debug")
    endif()
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# 主库：内存池
add_library(memPool
    src/memory_pool.cpp
    src/thread_cache_pool.cpp
)
target_include_directories(memPool PUBLIC include PRIVATE src)

# 示例：演示分配/释放
add_executable(pool_demo examples/demo.cpp)
target_link_libraries(pool_demo PRIVATE memPool)

add_executable(order_book_sim examples/order_book_sim.cpp)
target_link_libraries(order_book_sim PRIVATE memPool)

add_executable(rtos_task_queue examples/rtos_task_queue.cpp)
target_link_libraries(rtos_task_queue PRIVATE memPool)

# 单元测试（使用 Catch2 单头，若未安装则 fetch）
include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.5.2
)
FetchContent_MakeAvailable(Catch2)

find_package(Threads REQUIRED)
add_executable(pool_tests tests/test_memory_pool.cpp)
target_link_libraries(pool_tests PRIVATE memPool Catch2::Catch2WithMain Threads::Threads)
include(Catch)
# 将每个 TEST_CASE 注册为独立 CTest 项；PRE_TEST 兼容 VS 多配置生成器
catch_discover_tests(pool_tests DISCOVERY_MODE PRE_TEST)

if(ENABLE_SANITIZERS AND MSVC)
    hmp_deploy_msvc_asan_to(pool_tests)
    hmp_deploy_msvc_asan_to(pool_demo)
    hmp_deploy_msvc_asan_to(order_book_sim)
    hmp_deploy_msvc_asan_to(rtos_task_queue)
endif()

# Google Benchmark（可选，find_package 失败则跳过）
find_package(benchmark QUIET)
if(benchmark_FOUND)
    add_executable(pool_bench benchmark/bench_memory_pool.cpp)
    target_link_libraries(pool_bench PRIVATE memPool benchmark::benchmark Threads::Threads)
else()
    message(STATUS "google-benchmark not found, skipping pool_bench (install via apt/pacman/brew)")
endif()

# clangd 需要 compile_commands.json；Visual Studio 生成器不会自动产出。
# directory 固定为项目根，-I 也指向项目根下的 include，与源文件层级无关。
set(_hmp_compdb "${CMAKE_SOURCE_DIR}/compile_commands.json")
string(REPLACE "\\" "/" _hmp_root "${CMAKE_SOURCE_DIR}")
set(_hmp_inc_flag "-I${_hmp_root}/include")

set(_hmp_test_extra "")
if(DEFINED Catch2_SOURCE_DIR)
    string(REPLACE "\\" "/" _hmp_c2_root "${Catch2_SOURCE_DIR}")
    string(APPEND _hmp_test_extra " -I${_hmp_c2_root}/src")
endif()
if(DEFINED Catch2_BINARY_DIR)
    string(REPLACE "\\" "/" _hmp_c2_build "${Catch2_BINARY_DIR}")
    string(APPEND _hmp_test_extra " -I${_hmp_c2_build}/generated-includes")
endif()

set(_hmp_json "[\n")
set(_hmp_first TRUE)
foreach(_hmp_tgt memPool pool_demo pool_tests order_book_sim rtos_task_queue)
    if(NOT TARGET ${_hmp_tgt})
        continue()
    endif()
    get_target_property(_hmp_srcs ${_hmp_tgt} SOURCES)
    set(_hmp_extra "")
    if(_hmp_tgt STREQUAL "pool_tests")
        set(_hmp_extra "${_hmp_test_extra}")
    endif()
    foreach(_hmp_src ${_hmp_srcs})
        if(NOT _hmp_src MATCHES "\\.(cpp|cc|c|cxx)$")
            continue()
        endif()
        if(NOT IS_ABSOLUTE "${_hmp_src}")
            set(_hmp_src "${CMAKE_CURRENT_SOURCE_DIR}/${_hmp_src}")
        endif()
        file(TO_CMAKE_PATH "${_hmp_src}" _hmp_src)
        string(REPLACE "\\" "/" _hmp_src "${_hmp_src}")
        file(RELATIVE_PATH _hmp_rel "${CMAKE_SOURCE_DIR}" "${_hmp_src}")
        string(REPLACE "\\" "/" _hmp_rel "${_hmp_rel}")
        if(NOT _hmp_first)
            string(APPEND _hmp_json ",\n")
        endif()
        set(_hmp_first FALSE)
        string(APPEND _hmp_json "  {\n")
        string(APPEND _hmp_json "    \"directory\": \"${_hmp_root}\",\n")
        string(APPEND _hmp_json "    \"file\": \"${_hmp_src}\",\n")
        string(APPEND _hmp_json "    \"command\": \"clang++ -std=c++20 ${_hmp_inc_flag}${_hmp_extra} -c ${_hmp_rel}\"\n")
        string(APPEND _hmp_json "  }")
    endforeach()
endforeach()
if(TARGET pool_bench)
    get_target_property(_hmp_srcs pool_bench SOURCES)
    foreach(_hmp_src ${_hmp_srcs})
        if(NOT _hmp_src MATCHES "\\.(cpp|cc|c|cxx)$")
            continue()
        endif()
        if(NOT IS_ABSOLUTE "${_hmp_src}")
            set(_hmp_src "${CMAKE_CURRENT_SOURCE_DIR}/${_hmp_src}")
        endif()
        file(TO_CMAKE_PATH "${_hmp_src}" _hmp_src)
        string(REPLACE "\\" "/" _hmp_src "${_hmp_src}")
        file(RELATIVE_PATH _hmp_rel "${CMAKE_SOURCE_DIR}" "${_hmp_src}")
        string(REPLACE "\\" "/" _hmp_rel "${_hmp_rel}")
        if(NOT _hmp_first)
            string(APPEND _hmp_json ",\n")
        endif()
        set(_hmp_first FALSE)
        string(APPEND _hmp_json "  {\n")
        string(APPEND _hmp_json "    \"directory\": \"${_hmp_root}\",\n")
        string(APPEND _hmp_json "    \"file\": \"${_hmp_src}\",\n")
        string(APPEND _hmp_json "    \"command\": \"clang++ -std=c++20 ${_hmp_inc_flag} -c ${_hmp_rel}\"\n")
        string(APPEND _hmp_json "  }")
    endforeach()
endif()
string(APPEND _hmp_json "\n]\n")
file(WRITE "${_hmp_compdb}" "${_hmp_json}")
