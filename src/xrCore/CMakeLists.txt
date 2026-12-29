add_library(xrCore STATIC
    clsid.cpp
    cpuid.cpp
    crc32.cpp
    dump_string.cpp
    ShaderSourceCRC.cpp
    FileSystem.cpp
    FileSystem_borland.cpp
    file_stream_reader.cpp
    FS.cpp
    FTimer.cpp
    LocatorAPI.cpp
    LocatorAPI_auth.cpp
    LocatorAPI_defs.cpp
    Lock.cpp
    log.cpp
    LzHuf.cpp
    lzo_compressor.cpp
    memory_allocation_stats.cpp
    memory_monitor.cpp
    memory_usage.cpp
    mezz_stringbuffer.cpp
    Model.cpp
    NET_utils.cpp
    os_clipboard.cpp
    ppmd_compressor.cpp
    rt_compressor.cpp
    rt_compressor9.cpp
    rt_lzo1x_9x.cpp
    rt_lzo1x_d3.cpp
    ScopeLock.cpp
    stdafx.cpp
    stream_reader.cpp
    string_concatenations.cpp
    xrCore.cpp
    xrMemory.cpp
    xrMemory_debug.cpp
    xrMemory_pso_Copy.cpp
    xrMemory_pso_Fill.cpp
    xrMemory_pso_Fill32.cpp
    xrMemory_subst_msvc.cpp
    xrsharedmem.cpp
    xrstring.cpp
    xrSyncronize.cpp
    Xr_ini.cpp
    xr_shared.cpp
    xr_trims.cpp
    _compressed_normal.cpp
    _math.cpp
    _sphere.cpp
    _std_extensions.cpp
    third_party/minilzo/minilzo.c
)

if(XRAY_PORTABLE)
    target_sources(xrCore PRIVATE xrDebug_posix.cpp)
    if(XRAY_BUILD_PORTABLE_WINDOWS)
        target_sources(xrCore PRIVATE memory_usage_portable_windows.cpp)
        # windows.h does not combine with the engine's platform header.
        set_source_files_properties(memory_usage_portable_windows.cpp PROPERTIES
            SKIP_PRECOMPILE_HEADERS ON
            SKIP_UNITY_BUILD_INCLUSION ON
        )
    endif()
else()
    target_sources(xrCore PRIVATE xrDebugNew.cpp xrMemory_POOL.cpp)
endif()

if(XRAY_BUILD_WINDOWS_DX11)
    target_sources(xrCore PRIVATE
        blackbox/BlackBoxUI.cpp
        blackbox/BSUFunctions.cpp
        blackbox/CrashHandler.cpp
        blackbox/GetLoadedModules.cpp
        blackbox/IsNT.cpp
        blackbox/NT4ProcessInfo.cpp
        blackbox/stdafx_.cpp
        blackbox/TLHELPProcessInfo.cpp
    )
endif()

xray_apply_target_defaults(xrCore)
xray_target_windows_library_definitions(xrCore XRCORE_EXPORTS TRUE)
xray_target_pch(xrCore "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")
xray_target_resources(xrCore "${CMAKE_CURRENT_SOURCE_DIR}/xrCore.rc")

if(XRAY_BUILD_WINDOWS_DX11)
    target_compile_definitions(xrCore PRIVATE PURE_ALLOC)

    if(NOT XRAY_ENABLE_AVX)
        target_compile_definitions(xrCore PRIVATE PROFILER_OPTICK)
    endif()
endif()

if(XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
    set_source_files_properties(
        rt_lzo1x_9x.cpp
        rt_lzo1x_d3.cpp
        third_party/minilzo/minilzo.c
        PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing"
    )
endif()

if(XRAY_PORTABLE)
    set_source_files_properties(
        xrMemory_pso_Copy.cpp
        xrMemory_pso_Fill32.cpp
        PROPERTIES COMPILE_DEFINITIONS M_BORLAND
    )
endif()

target_include_directories(xrCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${XRAY_SOURCE_DIR}/3rd party"
        "${XRAY_SOURCE_DIR}/3rd party/optick-git/src"
        "${XRAY_SDK_DIR}/include/dxsdk"
)

target_link_libraries(xrCore PUBLIC xrProfiler)

xray_target_unity(xrCore 0 SKIP
    LzHuf.cpp
    Model.cpp
    rt_compressor.cpp
    rt_compressor9.cpp
    rt_lzo1x_9x.cpp
    rt_lzo1x_d3.cpp
    xrMemory_pso_Copy.cpp
    xrMemory_pso_Fill32.cpp
)
# CMake finds no precompiled header for the C source in xrCorePch.
set_source_files_properties(third_party/minilzo/minilzo.c PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
xray_target_core_pch(xrCore)
