xray_collect_vcxproj_sources(xrGame_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrGame.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_PORTABLE)
    # The legacy Lua Studio bridge loads a Windows debugger DLL and is only
    # referenced when USE_DEBUGGER + USE_LUA_STUDIO are enabled.
    list(FILTER xrGame_sources EXCLUDE REGEX "[/\\\\]xrServerEntities[/\\\\]lua_studio\\.cpp$")
    # The alternate script debugger is another Windows-only IDE integration
    # based on mailslots. None of these objects are used without USE_DEBUGGER.
    list(FILTER xrGame_sources EXCLUDE REGEX "[/\\\\]xrServerEntities[/\\\\]script_(callStack|debugger|debugger_threads|lua_helper)\\.cpp$")
endif()

add_library(xrGame STATIC ${xrGame_sources})

xray_apply_target_defaults(xrGame)
xray_target_windows_library_definitions(xrGame XRGAME_EXPORTS TRUE)
xray_target_pch(xrGame "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h" "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.cpp")
if(XRAY_COMPILER_FAMILY STREQUAL "clang" AND NOT XRAY_DISABLE_PCH AND NOT XRAY_MODULES)
    # Actor.h includes about 400 headers, and most sources need many of them.
    # It is not in StdAfx.h, because R4 uses that file too. GCC gains nothing:
    # it repeats the template instantiations of the header in each source.
    target_precompile_headers(xrGame PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/Actor.h>")
endif()

target_compile_definitions(xrGame PRIVATE dSINGLE)
if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    target_compile_definitions(xrGame PRIVATE STATIC_RENDERER_R5)
endif()

target_include_directories(xrGame
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrServerEntities"
        "${XRAY_SOURCE_DIR}/xrCDB"
        "${XRAY_SOURCE_DIR}/xrNetServer"
        "${XRAY_SOURCE_DIR}/xrPhysics"
        "${XRAY_SOURCE_DIR}/xrXMLParser"
        "${XRAY_SOURCE_DIR}/Layers/xrAPI"
        "${XRAY_SOURCE_DIR}/3rd party/luajit-2/src"
        "${XRAY_SOURCE_DIR}/3rd party/luabind"
        "${XRAY_SOURCE_DIR}/3rd party/cximage"
)

target_link_libraries(xrGame
    PRIVATE
        xrInputSystem
        ${XRAY_SDL3_TARGET}
    PUBLIC
        crypto
        CxImage
        luabind
        lua51
        ode
        xrAPI
        xrCDB
        xrCore
        xrNetServer
        xrPhysics
        xrXMLParser
)

# Files with an object of their own: the inverse kinematics sources define
# one-letter macros. PHNetState.cpp is also part of xrPhysics, and
# tests/memory_regressions replaces the last two, so each must be able to stay
# out of a link.
file(GLOB _xrGame_ik_sources "${CMAKE_CURRENT_SOURCE_DIR}/ik/*.c*")
xray_target_unity(xrGame 330 SKIP
    ${_xrGame_ik_sources}
    "${XRAY_SOURCE_DIR}/xrServerEntities/PHNetState.cpp"
    alife_object.cpp
    ui/UILines.cpp
)
