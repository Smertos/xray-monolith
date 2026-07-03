xray_collect_vcxproj_sources(ReShadeCompat_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/ReShadeCompat.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(ReShadeCompat STATIC ${ReShadeCompat_sources})

xray_apply_target_defaults(ReShadeCompat)
xray_target_pch(ReShadeCompat "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_compile_definitions(ReShadeCompat
    PRIVATE
        PURE_ALLOC
        XRCORE_EXPORTS
)

target_include_directories(ReShadeCompat
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SDK_DIR}/include"
)

target_link_libraries(ReShadeCompat
    PUBLIC
        xrCore
)
