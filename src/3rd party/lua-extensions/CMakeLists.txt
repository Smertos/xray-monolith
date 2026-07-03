xray_collect_vcxproj_sources(lua_extensions_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/lua_extensions.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(lua_extensions STATIC ${lua_extensions_sources})

xray_apply_target_defaults(lua_extensions)

target_compile_definitions(lua_extensions
    PRIVATE
        _WINDLL
        _CRT_SECURE_NO_WARNINGS
)

target_include_directories(lua_extensions
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/3rd party/luajit-2/src"
)

target_link_libraries(lua_extensions
    PUBLIC
        lua51
        ws2_32
)
