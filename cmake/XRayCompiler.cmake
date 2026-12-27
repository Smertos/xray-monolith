include_guard(GLOBAL)

function(xray_target_compiler_defaults target)
    target_compile_features(${target} INTERFACE cxx_std_17)

    if(XRAY_COMPILER_FAMILY STREQUAL "msvc")
        target_compile_options(${target} INTERFACE
            /MP
            /permissive-
            /Zc:__cplusplus
        )
    elseif(XRAY_COMPILER_FAMILY STREQUAL "mingw" OR XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
        if(XRAY_BUILD_NATIVE_LINUX)
            # Keep explicit xr_new/xalloc allocations on xrMemory, but do not
            # override global new/delete in native objects. Template code can
            # allocate in the executable and deallocate inside shared
            # libstdc++, which requires the process allocator on both sides.
            # xrMemory uses that allocator too, so both kinds still pair up.
            target_compile_definitions(${target} INTERFACE _MT XRAY_STATIC_BUILD NO_XRNEW)
            target_include_directories(${target} INTERFACE "${XRAY_SOURCE_DIR}/3rd party")
            target_compile_options(${target} INTERFACE
                $<$<COMPILE_LANGUAGE:CXX>:-fno-operator-names>
            )
        endif()

        if(XRAY_COMPILER_FAMILY STREQUAL "mingw")
            target_compile_options(${target} INTERFACE
                $<$<COMPILE_LANGUAGE:CXX>:-fms-extensions>
                $<$<COMPILE_LANGUAGE:CXX>:-fno-operator-names>
            )
        endif()
    endif()

    if(XRAY_ENABLE_AVX)
        if(XRAY_COMPILER_FAMILY STREQUAL "msvc")
            target_compile_options(${target} INTERFACE /arch:AVX)
        elseif(XRAY_COMPILER_FAMILY STREQUAL "mingw" OR XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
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

        if(XRAY_COMPILER_FAMILY STREQUAL "mingw")
            target_compile_definitions(${target} INTERFACE _MT)
        endif()
    endif()
endfunction()
