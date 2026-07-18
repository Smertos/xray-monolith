add_subdirectory(xrAPI)

if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    add_subdirectory(xrRenderPC_R5)
elseif(XRAY_BUILD_WINDOWS_DX11)
    add_subdirectory(xrRenderPC_R4)
endif()
