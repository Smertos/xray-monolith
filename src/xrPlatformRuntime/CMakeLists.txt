add_library(xrPlatformRuntime STATIC
    PlatformRuntime.cpp
    PlatformRuntime.h
    PlatformRuntimeBackend.h
)

xray_apply_target_defaults(xrPlatformRuntime)

target_link_libraries(xrPlatformRuntime PUBLIC xrInputContract)

target_include_directories(xrPlatformRuntime
    PUBLIC
        "${XRAY_SOURCE_DIR}"
)
