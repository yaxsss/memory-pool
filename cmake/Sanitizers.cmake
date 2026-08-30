# AddressSanitizer + UndefinedBehaviorSanitizer（Clang/GCC）
# MSVC 仅支持 AddressSanitizer（/fsanitize=address）

function(hmp_find_msvc_asan_runtime_dll out_var)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_arch x86_64)
        set(_host_dir Hostx64/x64)
    else()
        set(_arch i386)
        set(_host_dir Hostx86/x86)
    endif()

    set(_dll_names
        "clang_rt.asan_dynamic-${_arch}.dll"
        "clang_rt.asan_dbg_dynamic-${_arch}.dll"
    )

    set(_search_dirs)
    if(DEFINED ENV{VCToolsInstallDir})
        list(APPEND _search_dirs "$ENV{VCToolsInstallDir}/bin/${_host_dir}")
    endif()
    get_filename_component(_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    list(APPEND _search_dirs "${_compiler_dir}")

    foreach(_dir IN LISTS _search_dirs)
        foreach(_dll IN LISTS _dll_names)
            if(EXISTS "${_dir}/${_dll}")
                set(${out_var} "${_dir}/${_dll}" PARENT_SCOPE)
                return()
            endif()
        endforeach()
    endforeach()

    set(${out_var} "" PARENT_SCOPE)
endfunction()

function(hmp_enable_sanitizers)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(STATUS "Sanitizers enabled: address, undefined (${CMAKE_CXX_COMPILER_ID})")
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address,undefined)
    elseif(MSVC)
        hmp_find_msvc_asan_runtime_dll(_asan_dll)
        if(NOT _asan_dll)
            message(FATAL_ERROR
                "ENABLE_SANITIZERS: MSVC AddressSanitizer runtime not found "
                "(clang_rt.asan_dynamic-*.dll).\n"
                "Install the Visual Studio individual component "
                "'C++ AddressSanitizer' (Microsoft.VisualStudio.Component.VC.Asan):\n"
                "  Visual Studio Installer -> Modify -> Individual components -> search 'Address Sanitizer'\n"
                "For ASan + UBSan together, use WSL/Linux with Clang instead.")
        endif()
        set(HMP_MSVC_ASAN_RUNTIME_DLL "${_asan_dll}" CACHE INTERNAL "Path to MSVC ASan runtime DLL")
        message(STATUS "Sanitizers enabled: address only (MSVC)")
        message(STATUS "  ASan runtime: ${_asan_dll}")
        add_compile_options(/fsanitize=address)
        # /fsanitize=address 由 cl 编译驱动处理链接；传给 link.exe 会 LNK4044
    else()
        message(FATAL_ERROR "ENABLE_SANITIZERS: unsupported compiler ${CMAKE_CXX_COMPILER_ID}")
    endif()
endfunction()

# ASan DLL 不在 System32，需复制到 exe 同目录（或加入 PATH）
function(hmp_deploy_msvc_asan_to target)
    if(NOT HMP_MSVC_ASAN_RUNTIME_DLL)
        return()
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${HMP_MSVC_ASAN_RUNTIME_DLL}"
            "$<TARGET_FILE_DIR:${target}>"
        COMMENT "Deploy MSVC ASan runtime DLL for ${target}"
        VERBATIM)
endfunction()
