xray_collect_vcxproj_sources(OpenAL32_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/OpenAL-new.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_library(OpenAL32 STATIC ${OpenAL32_sources})

xray_apply_target_defaults(OpenAL32)

target_compile_definitions(OpenAL32
    PUBLIC
        AL_LIBTYPE_STATIC
    PRIVATE
        AL_BUILD_LIBRARY
        AL_ALEXT_PROTOTYPES
        ALC_API=
        AL_API=
        _WIN32
        NOMINMAX
        RESTRICT=__restrict
        _CRT_SECURE_NO_WARNINGS
        _DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR
)

target_include_directories(OpenAL32
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/common"
)

target_link_libraries(OpenAL32
    PUBLIC
        winmm
        dsound
        avrt
        mmdevapi
)
