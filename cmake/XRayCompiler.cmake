include_guard(GLOBAL)

# Strict ISO C++ for every C++ target. A macro, because the CMAKE_CXX_*
# variables must reach the scope of the caller.
macro(xray_configure_cxx_standard)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(_xray_cxx_standard 26) # 23 avoids PR c++/127218 completely.
    else()
        set(_xray_cxx_standard 26)
    endif()
    set(XRAY_CXX_STANDARD ${_xray_cxx_standard} CACHE INTERNAL "ISO C++ standard of all C++ code.")
    set(CMAKE_CXX_STANDARD ${XRAY_CXX_STANDARD})
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    xray_check_gcc_pr127218()
endmacro()

# GCC PR c++/127218: when GCC evaluates memchr, strchr, strrchr or strstr at
# compile time, it adds the offset of the pointer to the result twice. Since
# C++26, std::string_view::find() on constant text reaches this bug.
function(xray_check_gcc_pr127218)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        return()
    endif()

    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles([[
        constexpr char text[] = "--x";
        static_assert(__builtin_memchr(text + 1, 'x', 2) == text + 2);
        int main() {}
    ]] XRAY_GCC_FOLDS_MEMCHR_CORRECTLY)
    if(XRAY_GCC_FOLDS_MEMCHR_CORRECTLY)
        return()
    endif()

    message(WARNING
        "This GCC has bug PR c++/127218: it can compute a wrong result for a text search in constant data. "
        "The build keeps the memchr calls of the standard library out of compile-time evaluation. "
        "Do not call strchr, strrchr, strstr or memchr on constant text in a constexpr function.")
    # The compiler does not evaluate __builtin_assume_aligned() here. An
    # alignment of 1 is always true, and calls at run time do not change.
    add_compile_options(
        "$<$<COMPILE_LANGUAGE:CXX>:-D__builtin_memchr(s,c,n)=__builtin_memchr(__builtin_assume_aligned(s,1),c,n)>")
endfunction()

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

    if(XRAY_MODULES AND XRAY_COMPILER_FAMILY STREQUAL "clang")
        # For all targets: CMake compiles the interface of a module again for
        # each importer with different options.
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-Wno-include-angled-in-module-purview>)
        if(XRAY_MODULE_CACHE)
            # src/modules compiles std itself. CMake insists on a target for
            # it, so this gives it an empty module of another name.
            set(XRAY_STDLIB_MODULES_JSON "${CMAKE_CXX_STDLIB_MODULES_JSON}" PARENT_SCOPE)
            set(CMAKE_CXX_STDLIB_MODULES_JSON "${CMAKE_BINARY_DIR}/no_std.modules.json" PARENT_SCOPE)
            file(WRITE "${CMAKE_BINARY_DIR}/no_std.modules.json" 
                [[{"version": 1, "revision": 1, "modules": [{"logical-name": "xr.no_std", "source-path": "no_std.cppm", "is-std-library": true}]}]])
            file(WRITE "${CMAKE_BINARY_DIR}/no_std.cppm" "export module xr.no_std;\n")
        endif()
        if(XRAY_MODULES_COMMON_TEMPLATES)
            add_compile_definitions($<$<COMPILE_LANGUAGE:CXX>:XR_COMMON_TEMPLATES>)
        endif()
    endif()

    if(XRAY_MODULES AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        # GCC 16 fails to load parts of a module on demand ("recursive lazy
        # load", "Bad file data"). Loading each module at once works.
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-module-lazy>)
    endif()

    if(XRAY_COMPILER_FAMILY STREQUAL "clang")
        # The engine marks unused parameters as /**name/**/, which Clang reports
        # as a nested comment in each file that includes the header.
        add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-Wno-comment>)

        # Each of these found real errors, some of which only optimized builds
        # show. A function with a printf format needs XR_PRINTF_FORMAT to be
        # checked. load_data() writes through a const reference on purpose.
        set(_bugs
            -Werror=format
            -Werror=format-security
            -Werror=return-stack-address
            -Werror=tautological-compare
            -Werror=undefined-bool-conversion
            -Werror=uninitialized
            -Wno-uninitialized-const-pointer
            -Wno-uninitialized-const-reference
        )
        add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:${_bugs}>")
    endif()
endfunction()

# Compiles and links everything that is added later with a sanitizer. The tests
# then need the options that .github/workflows/linux-r5.yml sets.
function(xray_configure_sanitizer)
    if(NOT XRAY_SANITIZER)
        return()
    endif()
    if(NOT XRAY_BUILD_NATIVE_LINUX OR NOT XRAY_COMPILER_FAMILY STREQUAL "clang")
        message(FATAL_ERROR "XRAY_SANITIZER needs a native Linux build with Clang.")
    endif()

    if(XRAY_SANITIZER STREQUAL "address")
        set(_sanitizer -fsanitize=address,undefined
            "-fsanitize-ignorelist=${CMAKE_SOURCE_DIR}/tests/sanitizers/ignore.txt")
    elseif(XRAY_SANITIZER STREQUAL "thread")
        set(_sanitizer -fsanitize=thread)
    else()
        message(FATAL_ERROR "Unsupported XRAY_SANITIZER='${XRAY_SANITIZER}'. Expected address or thread.")
    endif()
    # Line tables are enough for the reports and keep the files small.
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:${_sanitizer};-fno-omit-frame-pointer;-gline-tables-only>")
    add_link_options(${_sanitizer})
endfunction()

function(xray_target_compiler_defaults target)
    target_compile_features(${target} INTERFACE cxx_std_${XRAY_CXX_STANDARD})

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
