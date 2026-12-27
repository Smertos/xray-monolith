xray_collect_vcxproj_sources(xrPhysics_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrPhysics.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(xrPhysics STATIC ${xrPhysics_sources})

xray_apply_target_defaults(xrPhysics)
xray_target_windows_library_definitions(xrPhysics XRPHYSICS_EXPORTS TRUE)
xray_target_pch(xrPhysics "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_compile_definitions(xrPhysics PRIVATE dSINGLE)

target_include_directories(xrPhysics
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrCDB"
        "${XRAY_SOURCE_DIR}/xrSound"
        "${XRAY_SOURCE_DIR}/Layers/xrAPI"
        "${XRAY_SOURCE_DIR}/xrServerEntities"
        "${XRAY_SOURCE_DIR}/3rd party/ode/include"
)

target_link_libraries(xrPhysics
    PUBLIC
        ode
        xrAPI
        xrCDB
        xrSound
)

file(GLOB _xrPhysics_collider_sources "${CMAKE_CURRENT_SOURCE_DIR}/tri-colliderknoopc/*.cpp")
xray_target_unity(xrPhysics 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" SKIP
    "${XRAY_SOURCE_DIR}/xrServerEntities/PHNetState.cpp"
    PHAICharacter.cpp
    PHCharacter.cpp
    PHSimpleCharacter.cpp
    ${_xrPhysics_collider_sources}
)
xray_target_core_pch(xrPhysics)
