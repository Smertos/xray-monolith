xray_collect_vcxproj_sources(xrRender_R4_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrRender_R4.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(xrRender_R4 STATIC ${xrRender_R4_sources})

if(MINGW)
    target_sources(xrRender_R4 PRIVATE "${XRAY_SOURCE_DIR}/Layers/xrRender/nvapi_mingw_stub.cpp")
endif()

xray_apply_target_defaults(xrRender_R4)
xray_target_windows_library_definitions(xrRender_R4 XRRENDER_R4_EXPORTS TRUE)
xray_target_pch(xrRender_R4 "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")
set_source_files_properties(
    "${XRAY_SOURCE_DIR}/Layers/xrRender/ScreenshotRequestQueue.cpp"
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)

target_compile_definitions(xrRender_R4
    PRIVATE
        USE_DX11
)

target_include_directories(xrRender_R4
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/Layers/xrRender"
        "${XRAY_SOURCE_DIR}/Layers/xrRenderDX10"
        "${XRAY_SOURCE_DIR}/Include"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrEngine"
        "${XRAY_SOURCE_DIR}/3rd party/imgui"
        "${XRAY_SOURCE_DIR}/3rd party/luajit-2/src"
        "${XRAY_SOURCE_DIR}/3rd party/luabind"
        "${XRAY_SDK_DIR}/include"
        "${XRAY_SDK_DIR}/include/OpenAutomate"
        "${XRAY_SDK_DIR}/include/nvapi"
        "${XRAY_SDK_DIR}/include/dxsdk"
)

target_link_libraries(xrRender_R4
    PUBLIC
        xrAPI
        xrCore
        xray_import_d3d11
        xray_import_dxgi
        xray_import_d3d10
        xray_import_dxguid
        xray_import_d3dcompiler
        "${XRAY_SDK_DIR}/libraries/x64/d3dx10.lib"
        "${XRAY_SDK_DIR}/libraries/x64/d3dx9.lib"
    PRIVATE
        xrImageCodec
)
