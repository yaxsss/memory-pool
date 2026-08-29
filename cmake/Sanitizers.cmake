# AddressSanitizer + UndefinedBehaviorSanitizer（Clang/GCC）
# MSVC 仅支持 AddressSanitizer（/fsanitize=address）

function(hmp_enable_sanitizers)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(STATUS "Sanitizers enabled: address, undefined (${CMAKE_CXX_COMPILER_ID})")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address,undefined)
    elseif(MSVC)
        message(STATUS "Sanitizers enabled: address only (MSVC has no -fsanitize=undefined)")
        message(STATUS "  Requires VS component 'C++ AddressSanitizer'; for ASan+UBSan use Clang on Linux/WSL")
        add_compile_options(/fsanitize=address)
        # /fsanitize=address 由 cl 编译驱动处理链接；传给 link.exe 会 LNK4044
    else()
        message(FATAL_ERROR "ENABLE_SANITIZERS: unsupported compiler ${CMAKE_CXX_COMPILER_ID}")
    endif()
endfunction()
