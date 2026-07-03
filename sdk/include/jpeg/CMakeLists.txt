xray_collect_vcxproj_sources(libjpeg_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/libjpeg.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

list(FILTER libjpeg_sources EXCLUDE REGEX "/(ansi2knr|cdjpeg|cjpeg|ckconfig|djpeg|example|jpegtran|rd[^/]*|wr[^/]*|jmemdos|jmemmac|jmemname|jmemnobs)\\.c$")

add_library(libjpeg_static STATIC ${libjpeg_sources})

xray_apply_target_defaults(libjpeg_static)

target_include_directories(libjpeg_static
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/.."
)
