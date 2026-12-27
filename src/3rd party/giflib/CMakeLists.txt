xray_collect_vcxproj_sources(giflib_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/giflib.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(giflib STATIC ${giflib_sources})

xray_apply_target_defaults(giflib)

target_include_directories(giflib
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

xray_target_unity(giflib 0)
