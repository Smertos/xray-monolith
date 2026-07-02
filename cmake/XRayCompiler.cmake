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
        target_compile_options(${target} INTERFACE
            -fpermissive
        )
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
        target_compile_definitions(${target} INTERFACE
            WIN32
            _WINDOWS
            NDEBUG
            _SECURE_SCL=0
        )
    endif()
endfunction()
