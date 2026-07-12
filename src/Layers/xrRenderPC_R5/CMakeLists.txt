find_package(Vulkan 1.1 REQUIRED)

add_library(xrRenderPC_R5 STATIC
    R5RenderDeviceRender.cpp
    R5RenderDeviceRender.h
)

xray_apply_target_defaults(xrRenderPC_R5)

target_include_directories(xrRenderPC_R5
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/Include"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrEngine"
)

target_link_libraries(xrRenderPC_R5 PUBLIC Vulkan::Vulkan xrCore)
target_compile_definitions(xrRenderPC_R5 PRIVATE XRAY_R5_V1)
