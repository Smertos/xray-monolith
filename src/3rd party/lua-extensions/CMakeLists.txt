xray_collect_vcxproj_sources(lua_extensions_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/lua_extensions.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(NOT WIN32 AND NOT XW_WINDOWS)
    list(FILTER lua_extensions_sources EXCLUDE REGEX "[/\\\\]luasocket[/\\\\]wsocket\\.c$")
    list(APPEND lua_extensions_sources "${CMAKE_CURRENT_SOURCE_DIR}/luasocket/usocket.c")
endif()

if(XW_WINDOWS)
    list(FILTER lua_extensions_sources EXCLUDE REGEX "usocket")
endif()
add_library(lua_extensions STATIC ${lua_extensions_sources})
if(XW_WINDOWS)
    file(GLOB _xw_win_c "${CMAKE_CURRENT_SOURCE_DIR}/luasocket/*.c")
    set_source_files_properties(${_xw_win_c} PROPERTIES COMPILE_OPTIONS "-D_WIN32")
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/lfs.c" PROPERTIES COMPILE_OPTIONS "-include;xw_lfs.h")
endif()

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

target_link_libraries(lua_extensions PUBLIC lua51)
if(WIN32)
    target_link_libraries(lua_extensions PUBLIC ws2_32)
endif()
