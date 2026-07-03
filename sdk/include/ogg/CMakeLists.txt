xray_collect_vcxproj_sources(libogg_static_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/libogg_static.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(libogg_static STATIC ${libogg_static_sources})

xray_apply_target_defaults(libogg_static)

target_include_directories(libogg_static
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
)
