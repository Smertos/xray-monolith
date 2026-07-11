xray_collect_vcxproj_sources(xrGame_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrGame.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(xrGame STATIC ${xrGame_sources})

xray_apply_target_defaults(xrGame)
xray_target_windows_library_definitions(xrGame XRGAME_EXPORTS TRUE)
xray_target_pch(xrGame "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.h" "${CMAKE_CURRENT_SOURCE_DIR}/StdAfx.cpp")

target_compile_definitions(xrGame PRIVATE dSINGLE)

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
