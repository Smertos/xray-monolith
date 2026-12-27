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
    xrMemory_align.cpp
    xrMemory_debug.cpp
    xrMemory_POOL.cpp
    xrMemory_pso_Copy.cpp
    xrMemory_pso_Fill.cpp
    xrMemory_pso_Fill32.cpp
    xrMemory_subst_borland.cpp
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

if(XRAY_BUILD_NATIVE_LINUX)
    target_sources(xrCore PRIVATE xrDebug_posix.cpp)
else()
    target_sources(xrCore PRIVATE xrDebugNew.cpp)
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

if(XRAY_COMPILER_FAMILY STREQUAL "mingw" OR XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
    set_source_files_properties(crc32.cpp PROPERTIES COMPILE_OPTIONS "-msse4.2")
    if(XRAY_COMPILER_FAMILY STREQUAL "clang")
        # Clang rejects a precompiled header made without -msse4.2.
        set_source_files_properties(crc32.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    endif()
    set_source_files_properties(
        rt_lzo1x_9x.cpp
        rt_lzo1x_d3.cpp
        third_party/minilzo/minilzo.c
        PROPERTIES COMPILE_OPTIONS "-fno-strict-aliasing"
    )
endif()

if(XRAY_BUILD_NATIVE_LINUX)
    set_source_files_properties(
        xrMemory_pso_Copy.cpp
        xrMemory_pso_Fill32.cpp
        PROPERTIES COMPILE_DEFINITIONS M_BORLAND
    )
endif()

if(XRAY_COMPILER_FAMILY STREQUAL "mingw")
    target_compile_definitions(xrCore PRIVATE NO_BUG_TRAP)
endif()

target_include_directories(xrCore
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${XRAY_SOURCE_DIR}/3rd party"
        "${XRAY_SOURCE_DIR}/3rd party/optick-git/src"
        "${XRAY_SDK_DIR}/include/dxsdk"
)

if(XRAY_COMPILER_FAMILY STREQUAL "mingw" OR XRAY_COMPILER_FAMILY STREQUAL "gcc" OR XRAY_COMPILER_FAMILY STREQUAL "clang")
    target_link_libraries(xrCore PUBLIC stdc++fs)
endif()

xray_target_unity(xrCore 24 SKIP
    LzHuf.cpp
    Model.cpp
    crc32.cpp
    rt_compressor.cpp
    rt_compressor9.cpp
    rt_lzo1x_9x.cpp
    rt_lzo1x_d3.cpp
    xrMemory_pso_Copy.cpp
    xrMemory_pso_Fill32.cpp
)
