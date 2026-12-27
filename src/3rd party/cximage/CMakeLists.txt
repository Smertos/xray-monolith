xray_collect_vcxproj_sources(CxImage_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/cximage.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(CxImage STATIC ${CxImage_sources})

xray_apply_target_defaults(CxImage)

target_compile_definitions(CxImage
    PRIVATE
        _LIB
        JAS_WIN_MSVC_BUILD
        CXIMAGE_BUILD
)

target_include_directories(CxImage
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}"
)

target_link_libraries(CxImage
    PUBLIC
        xrCore
        libjpeg_static
)

xray_target_unity(CxImage 0)
