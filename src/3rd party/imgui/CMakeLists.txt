xray_collect_vcxproj_sources(imgui_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/imgui.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(imgui STATIC ${imgui_sources})

xray_apply_target_defaults(imgui)

target_include_directories(imgui
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${XRAY_SDK_DIR}/include/dxsdk"
)
