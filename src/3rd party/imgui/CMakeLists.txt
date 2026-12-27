xray_collect_vcxproj_sources(imgui_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/imgui.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_PORTABLE)
    # R5 provides its own renderer integration. The bundled DX backends are
    # Windows-only and are not part of the native Vulkan dependency graph.
    list(FILTER imgui_sources EXCLUDE REGEX "[/\\\\]backends[/\\\\]imgui_impl_dx(9|10|11)\\.cpp$")
endif()

add_library(imgui STATIC ${imgui_sources})

xray_apply_target_defaults(imgui)

if(XRAY_BUILD_PORTABLE_WINDOWS)
    # The engine gives Dear ImGui its own clipboard and input functions.
    target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_WIN32_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
endif()

target_include_directories(imgui
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${XRAY_SDK_DIR}/include/dxsdk"
)

xray_target_unity(imgui 0)
