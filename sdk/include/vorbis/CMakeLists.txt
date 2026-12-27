xray_collect_vcxproj_sources(libvorbis_static_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/libvorbis_static.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(libvorbis_static STATIC ${libvorbis_static_sources})

xray_apply_target_defaults(libvorbis_static)

target_compile_definitions(libvorbis_static
    PRIVATE
        ANALYSIS
)

target_include_directories(libvorbis_static
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/lib"
)

target_link_libraries(libvorbis_static
    PUBLIC
        libogg_static
)

xray_target_unity(libvorbis_static 0 SKIP
    lib/floor1.c
    lib/info.c
    lib/res0.c
    lib/sharedbook.c
    lib/window.c
)

xray_collect_vcxproj_sources(libvorbisfile_static_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/libvorbisfile_static.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(libvorbisfile_static STATIC ${libvorbisfile_static_sources})

xray_apply_target_defaults(libvorbisfile_static)

target_include_directories(libvorbisfile_static
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
)

target_link_libraries(libvorbisfile_static
    PUBLIC
        libvorbis_static
        libogg_static
)
