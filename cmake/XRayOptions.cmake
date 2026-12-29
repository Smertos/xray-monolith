include_guard(GLOBAL)

set(XRAY_VALID_BUILD_VARIANTS dx11 dx11-avx profiled-dx11 r5-vulkan linux-gcc)

function(xray_configure_options)
    set(XRAY_BUILD_VARIANT "dx11" CACHE STRING "Selected xray-monolith build variant.")
    set_property(CACHE XRAY_BUILD_VARIANT PROPERTY STRINGS ${XRAY_VALID_BUILD_VARIANTS})

    option(XRAY_BUILD_WINDOWS_DX11 "Configure the Windows DX11 build path." ON)
    option(XRAY_BUILD_MSVC "Configure for Windows MSVC builds." OFF)
    option(XRAY_BUILD_NATIVE_LINUX "Configure the native Linux design path." OFF)
    option(XRAY_BUILD_PORTABLE_WINDOWS "Build Windows R5 from the portable code, without the Windows SDK." OFF)
    option(XRAY_ENABLE_PROFILER "Enable ProfiledDX11 profiler definitions." OFF)
    # The Windows toolchain has only the parts of the Windows SDK that the game needs.
    option(XRAY_ENABLE_TRACY "Contain the Tracy profiler, which waits until a program connects." ${XRAY_BUILD_NATIVE_LINUX})
    option(XRAY_ENABLE_AVX "Enable AVX compiler flags for the selected variant." OFF)
    option(XRAY_ENABLE_OPTIONAL_INTEGRATIONS "Enable optional third-party integrations when available." ON)
    option(XRAY_DISABLE_PCH "Disable CMake precompiled-header helpers." OFF)
    option(XRAY_UNITY_BUILD "Compile many sources of a target as one translation unit." OFF)
    set(XRAY_SANITIZER "" CACHE STRING "Clang on Linux: 'address' also finds undefined behaviour, 'thread' finds data races.")
    set_property(CACHE XRAY_SANITIZER PROPERTY STRINGS "" address thread)

    if(NOT XRAY_BUILD_VARIANT IN_LIST XRAY_VALID_BUILD_VARIANTS)
        message(FATAL_ERROR "Unsupported XRAY_BUILD_VARIANT='${XRAY_BUILD_VARIANT}'. Expected one of: ${XRAY_VALID_BUILD_VARIANTS}")
    endif()

    if(XRAY_BUILD_VARIANT STREQUAL "dx11-avx" AND NOT XRAY_ENABLE_AVX)
        message(FATAL_ERROR "XRAY_BUILD_VARIANT=dx11-avx requires XRAY_ENABLE_AVX=ON.")
    endif()

    if(XRAY_BUILD_VARIANT STREQUAL "profiled-dx11" AND NOT XRAY_ENABLE_PROFILER)
        message(FATAL_ERROR "XRAY_BUILD_VARIANT=profiled-dx11 requires XRAY_ENABLE_PROFILER=ON.")
    endif()

    if(XRAY_BUILD_VARIANT STREQUAL "linux-gcc" AND NOT XRAY_BUILD_NATIVE_LINUX)
        message(FATAL_ERROR "XRAY_BUILD_VARIANT=linux-gcc requires XRAY_BUILD_NATIVE_LINUX=ON.")
    endif()

    if(XRAY_BUILD_NATIVE_LINUX)
        if(XRAY_BUILD_WINDOWS_DX11 OR XRAY_BUILD_MSVC)
            message(FATAL_ERROR
                "XRAY_BUILD_NATIVE_LINUX=ON cannot be combined with Windows or MSVC build options. "
                "Use XRAY_BUILD_WINDOWS_DX11=OFF and XRAY_BUILD_MSVC=OFF.")
        endif()

        if(NOT XRAY_BUILD_VARIANT STREQUAL "r5-vulkan" AND NOT XRAY_BUILD_VARIANT STREQUAL "linux-gcc")
            message(FATAL_ERROR
                "Native Linux production rendering supports only XRAY_BUILD_VARIANT=r5-vulkan. "
                "XRAY_BUILD_VARIANT=linux-gcc remains available as the neutral test scaffold.")
        endif()
    endif()

    if(XRAY_BUILD_PORTABLE_WINDOWS AND (XRAY_BUILD_NATIVE_LINUX OR XRAY_BUILD_WINDOWS_DX11 OR XRAY_BUILD_MSVC
        OR XRAY_ENABLE_PROFILER OR NOT WIN32 OR NOT XRAY_BUILD_VARIANT STREQUAL "r5-vulkan"))
        message(FATAL_ERROR "XRAY_BUILD_PORTABLE_WINDOWS=ON supports only R5 without the profiler. Use the preset windows-r5-vulkan.")
    endif()

    if(XRAY_ENABLE_TRACY AND NOT XRAY_BUILD_NATIVE_LINUX)
        message(FATAL_ERROR "XRAY_ENABLE_TRACY=ON needs a native Linux build.")
    endif()

    # Code that needs neither the Windows SDK nor Direct3D: SDL3, Vulkan, and
    # the POSIX side of the engine.
    if(XRAY_BUILD_NATIVE_LINUX OR XRAY_BUILD_PORTABLE_WINDOWS)
        set(XRAY_PORTABLE ON CACHE INTERNAL "Build the portable side of the engine.")
    else()
        set(XRAY_PORTABLE OFF CACHE INTERNAL "Build the portable side of the engine.")
    endif()

    if(XRAY_BUILD_MSVC AND NOT MSVC)
        message(WARNING "XRAY_BUILD_MSVC=ON but this host did not detect MSVC. This preset is a Windows shape only unless configured with MSVC.")
    endif()

    if(MSVC)
        set(XRAY_COMPILER_FAMILY "msvc" CACHE INTERNAL "Normalized compiler family.")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU")
        set(XRAY_COMPILER_FAMILY "gcc" CACHE INTERNAL "Normalized compiler family.")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(XRAY_COMPILER_FAMILY "clang" CACHE INTERNAL "Normalized compiler family.")
    else()
        set(XRAY_COMPILER_FAMILY "${CMAKE_CXX_COMPILER_ID}" CACHE INTERNAL "Normalized compiler family.")
    endif()

    if(XRAY_BUILD_NATIVE_LINUX)
        if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
            set(XRAY_PLATFORM_FAMILY "linux-vulkan" CACHE INTERNAL "Normalized platform family.")
        else()
            set(XRAY_PLATFORM_FAMILY "linux-native" CACHE INTERNAL "Normalized platform family.")
        endif()
    elseif(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
        set(XRAY_PLATFORM_FAMILY "windows-vulkan" CACHE INTERNAL "Normalized platform family.")
    elseif(XRAY_BUILD_WINDOWS_DX11)
        set(XRAY_PLATFORM_FAMILY "windows-dx11" CACHE INTERNAL "Normalized platform family.")
    else()
        set(XRAY_PLATFORM_FAMILY "unknown" CACHE INTERNAL "Normalized platform family.")
    endif()
endfunction()

function(xray_configure_output_directories)
    set(XRAY_BUILD_ROOT "${CMAKE_SOURCE_DIR}/_build" CACHE PATH "xray-monolith build output root.")
    set(XRAY_GAME_DIR "${XRAY_BUILD_ROOT}/_game" CACHE PATH "xray-monolith game output root.")
    set(XRAY_GAME_BIN_DIR "${XRAY_GAME_DIR}/bin_dbg" CACHE PATH "xray-monolith executable output directory.")

    set(XRAY_OUTPUT_IDENTITY "${XRAY_PLATFORM_FAMILY}-${XRAY_COMPILER_FAMILY}")
    set(_xray_legacy_library_dir "${XRAY_BUILD_ROOT}/lib/${XRAY_BUILD_VARIANT}")
    set(_xray_legacy_intermediate_dir "${XRAY_BUILD_ROOT}/intermediate/${XRAY_BUILD_VARIANT}")
    if(NOT DEFINED XRAY_LIBRARY_DIR OR XRAY_LIBRARY_DIR STREQUAL "${_xray_legacy_library_dir}")
        set(XRAY_LIBRARY_DIR
            "${_xray_legacy_library_dir}/${XRAY_OUTPUT_IDENTITY}"
            CACHE PATH "xray-monolith import/static library output directory." FORCE)
    endif()
    if(NOT DEFINED XRAY_INTERMEDIATE_DIR OR XRAY_INTERMEDIATE_DIR STREQUAL "${_xray_legacy_intermediate_dir}")
        set(XRAY_INTERMEDIATE_DIR
            "${_xray_legacy_intermediate_dir}/${XRAY_OUTPUT_IDENTITY}"
            CACHE PATH "xray-monolith intermediate output directory." FORCE)
    endif()

    set(XRAY_SDK_DIR "${CMAKE_SOURCE_DIR}/sdk" CACHE PATH "xray-monolith SDK directory.")
    set(XRAY_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src" CACHE PATH "xray-monolith source directory.")

    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${XRAY_GAME_BIN_DIR}" PARENT_SCOPE)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY
        "${XRAY_BUILD_ROOT}/bin/${XRAY_BUILD_VARIANT}/${XRAY_OUTPUT_IDENTITY}"
        PARENT_SCOPE)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${XRAY_LIBRARY_DIR}" PARENT_SCOPE)
endfunction()

function(xray_print_configuration_summary)
    message(STATUS "xray-monolith branch scaffold")
    message(STATUS "  variant: ${XRAY_BUILD_VARIANT}")
    message(STATUS "  platform family: ${XRAY_PLATFORM_FAMILY}")
    message(STATUS "  compiler family: ${XRAY_COMPILER_FAMILY}")
    message(STATUS "  C compiler: ${CMAKE_C_COMPILER}")
    message(STATUS "  CXX compiler: ${CMAKE_CXX_COMPILER}")
    message(STATUS "  game bin dir: ${XRAY_GAME_BIN_DIR}")
    message(STATUS "  library dir: ${XRAY_LIBRARY_DIR}")
    message(STATUS "  intermediate dir: ${XRAY_INTERMEDIATE_DIR}")
    message(STATUS "  AVX: ${XRAY_ENABLE_AVX}")
    message(STATUS "  profiler: ${XRAY_ENABLE_PROFILER}")
    message(STATUS "  Tracy: ${XRAY_ENABLE_TRACY}")
    message(STATUS "  PCH disabled: ${XRAY_DISABLE_PCH}")
    message(STATUS "  unity build: ${XRAY_UNITY_BUILD}")
endfunction()
