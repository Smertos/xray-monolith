xray_collect_vcxproj_sources(crypto_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/crypto.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(crypto STATIC ${crypto_sources})

xray_apply_target_defaults(crypto)

target_compile_definitions(crypto
    PRIVATE
        CRYPTO_BUILD
        _CRT_SECURE_NO_WARNINGS
)

target_include_directories(crypto
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/openssl"
        "${XRAY_SDK_DIR}/include"
        "${XRAY_SOURCE_DIR}/Include"
)

target_link_libraries(crypto
    PUBLIC
        xrCore
)
