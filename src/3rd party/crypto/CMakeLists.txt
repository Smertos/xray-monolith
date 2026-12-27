xray_collect_vcxproj_sources(crypto_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/crypto.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(NOT WIN32)
    set(crypto_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/crypto.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/xr_dsa.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/xr_sha.cpp"
    )
    find_package(OpenSSL REQUIRED COMPONENTS Crypto)
endif()

if(XRAY_BUILD_PORTABLE_WINDOWS)
    list(REMOVE_ITEM crypto_sources "${CMAKE_CURRENT_SOURCE_DIR}/openssl/src/rand_win.c")
    list(APPEND crypto_sources "${CMAKE_CURRENT_SOURCE_DIR}/rand_portable_windows.c")
endif()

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
        "${XRAY_SDK_DIR}/include"
        "${XRAY_SOURCE_DIR}/Include"
)

if(WIN32)
    target_include_directories(crypto PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/openssl")
    target_compile_definitions(crypto PRIVATE XRAY_BUNDLED_OPENSSL)
endif()

target_link_libraries(crypto
    PUBLIC
        xrCore
)

if(NOT WIN32)
    target_link_libraries(crypto PUBLIC OpenSSL::Crypto)
    # The bundled OpenSSL sources are C, which has no precompiled header.
    xray_target_core_pch(crypto)
endif()

if(NOT WIN32)
    # The bundled OpenSSL sources do not combine.
    xray_target_unity(crypto 0)
endif()
