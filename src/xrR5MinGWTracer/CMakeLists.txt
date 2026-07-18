if(NOT WIN32 OR NOT MINGW OR NOT XRAY_BUILD_MINGW OR XRAY_BUILD_NATIVE_LINUX OR
    NOT XRAY_BUILD_VARIANT STREQUAL "r5-vulkan" OR
    NOT XRAY_PLATFORM_FAMILY STREQUAL "windows-vulkan")
    message(FATAL_ERROR
        "xrR5MinGWTracer is available only for the MinGW Windows r5-vulkan configuration")
endif()

if(NOT TARGET xrRenderPC_R5Core OR NOT TARGET xrSdlPlatformRuntime)
    message(FATAL_ERROR
        "xrR5MinGWTracer requires the xrRenderPC_R5Core and xrSdlPlatformRuntime targets")
endif()

add_executable(xray_r5_mingw_tracer
    main.cpp
)

xray_apply_target_defaults(xray_r5_mingw_tracer)

set_target_properties(xray_r5_mingw_tracer PROPERTIES
    OUTPUT_NAME "XRayR5MinGWTracer"
)

target_link_libraries(xray_r5_mingw_tracer
    PRIVATE
        xrRenderPC_R5Core
        xrSdlPlatformRuntime
)

xray_stage_runtime_dlls(xray_r5_mingw_tracer NO_AGGREGATE)
