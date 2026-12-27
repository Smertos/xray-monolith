xray_collect_vcxproj_sources(libtheora_static_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/libtheora_static.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(libtheora_static STATIC ${libtheora_static_sources})

xray_apply_target_defaults(libtheora_static)

target_compile_definitions(libtheora_static
    PRIVATE
        _CRT_SECURE_NO_DEPRECATE
        _CRT_NONSTDC_NO_DEPRECATE
        _BIND_TO_CURRENT_CRT_VERSION
)

target_include_directories(libtheora_static
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
)

target_link_libraries(libtheora_static
    PUBLIC
        libogg_static
)

xray_target_unity(libtheora_static 0 SKIP lib/huffdec.c)
