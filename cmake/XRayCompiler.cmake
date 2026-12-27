include_guard(GLOBAL)

function(xray_configure_ccache)
    option(XRAY_ENABLE_CCACHE "Compile through ccache when it is installed." ON)
    if(NOT XRAY_ENABLE_CCACHE OR XRAY_COMPILER_FAMILY STREQUAL "msvc")
        return()
    endif()

    find_program(XRAY_CCACHE_PROGRAM ccache)
    mark_as_advanced(XRAY_CCACHE_PROGRAM)
    if(NOT XRAY_CCACHE_PROGRAM)
        return()
    endif()

    # ccache caches precompiled headers only with this sloppiness. Depend mode
    # makes it safe: the default mode also compares preprocessed text, which
    # hides a changed #define, and then restores a stale precompiled header.
    set(_launcher "${XRAY_CCACHE_PROGRAM}"
        "depend_mode=true" "sloppiness=pch_defines,time_macros")
    foreach(_language IN ITEMS C CXX)
        if(NOT CMAKE_${_language}_COMPILER_LAUNCHER)
            set(CMAKE_${_language}_COMPILER_LAUNCHER "${_launcher}" PARENT_SCOPE)
        endif()
    endforeach()
    message(STATUS "Compiling through ccache: ${XRAY_CCACHE_PROGRAM}")
endfunction()

# For every target that is added later, vendored code included.
function(xray_configure_code_generation)
    if(NOT XRAY_COMPILER_FAMILY STREQUAL "msvc")
        # The engine reads floats through integer pointers, for example in the
        # collision code (OPC_FPU.h). MSVC allows that. GCC and Clang do not by
        # default, and then use values from before the float was written.
        add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-fno-strict-aliasing>)
    endif()

    if(XRAY_COMPILER_FAMILY STREQUAL "clang")
        # The engine marks unused parameters as /**name/**/, which Clang reports
        # as a nested comment in each file that includes the header.
        add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-Wno-comment>)
    endif()
endfunction()

function(xray_target_compiler_defaults target)
    target_compile_features(${target} INTERFACE cxx_std_17)

    if(XRAY_COMPILER_FAMILY STREQUAL "msvc")
        target_compile_options(${target} INTERFACE
            /MP
            /permissive-
            /Zc:__cplusplus
        )
    elseif(XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
        if(XRAY_PORTABLE)
            # Keep explicit xr_new/xalloc allocations on xrMemory, but do not
            # override global new/delete in native objects. Template code can
            # allocate in the executable and deallocate inside shared
            # libstdc++, which requires the process allocator on both sides.
            # xrMemory uses that allocator too, so both kinds still pair up.
            target_compile_definitions(${target} INTERFACE _MT XRAY_STATIC_BUILD NO_XRNEW)
            target_include_directories(${target} INTERFACE "${XRAY_SOURCE_DIR}/3rd party")
        endif()
        if(XRAY_BUILD_PORTABLE_WINDOWS)
            # _WIN32 is defined as on every Windows compiler. This selects the
            # portable code where _WIN32 alone would select windows.h.
            target_compile_definitions(${target} INTERFACE XRAY_PORTABLE_WINDOWS)
        endif()

        if(XRAY_COMPILER_FAMILY STREQUAL "gcc")
            # A large precompiled header alone exceeds the default limit, so
            # GCC collects garbage all the time. This does not change its output.
            target_compile_options(${target} INTERFACE
                $<$<COMPILE_LANGUAGE:CXX>:--param=ggc-min-heapsize=524288>
            )
        endif()
    endif()

    if(XRAY_ENABLE_AVX)
        if(XRAY_COMPILER_FAMILY STREQUAL "msvc")
            target_compile_options(${target} INTERFACE /arch:AVX)
        elseif(XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
            target_compile_options(${target} INTERFACE -mavx)
        endif()
    endif()
endfunction()

function(xray_target_windows_defaults target)
    if(XRAY_BUILD_WINDOWS_DX11)
        target_include_directories(${target} INTERFACE
            "${XRAY_SOURCE_DIR}/3rd party"
            "${XRAY_SDK_DIR}/include"
            "${XRAY_SDK_DIR}/include/OpenAutomate"
            "${XRAY_SOURCE_DIR}/Include"
        )

        target_compile_definitions(${target} INTERFACE
            WIN32
            _WINDOWS
            NDEBUG
            _SECURE_SCL=0
            _VC80_UPGRADE=0x0710
            _SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS
            WINVER=0x0600
            _WIN32_WINNT=0x0600
        )
    endif()
endfunction()
