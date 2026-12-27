add_library(xrSdlPlatformRuntime STATIC
    ../xrEngine/Platform/SdlKeyboardTranslation.cpp
    ../xrEngine/Platform/SdlKeyboardTranslation.h
    ../xrEngine/Platform/SdlPlatformRuntime.cpp
    ../xrEngine/Platform/SdlPlatformRuntime.h
    ../xrEngine/Platform/SdlCursorPolicy.h
    ../xrEngine/Platform/SdlMouseTranslation.h
    ../xrEngine/Platform/SdlVulkanBridge.h
)

xray_apply_target_defaults(xrSdlPlatformRuntime)
target_compile_definitions(xrSdlPlatformRuntime PRIVATE XRAY_SDL_PLATFORM_RUNTIME_STANDALONE)

target_include_directories(xrSdlPlatformRuntime
    PUBLIC
        "${XRAY_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrEngine/Platform"
)

target_link_libraries(xrSdlPlatformRuntime
    PUBLIC
        xrPlatformRuntime
        ${XRAY_SDL3_TARGET}
)

if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    target_compile_definitions(xrSdlPlatformRuntime PRIVATE STATIC_RENDERER_R5)
    target_link_libraries(xrSdlPlatformRuntime PRIVATE xrRenderPC_R5Core)
endif()

xray_target_unity(xrSdlPlatformRuntime 0)
