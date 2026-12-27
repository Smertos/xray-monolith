xray_collect_vcxproj_sources(OpenAL32_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/OpenAL-new.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_BUILD_PORTABLE_WINDOWS)
    # The Windows backends need the Windows SDK. SDL uses the same system API.
    list(FILTER OpenAL32_sources EXCLUDE REGEX "/backends/(dsound|wasapi|winmm)\\.cpp$")
    list(APPEND OpenAL32_sources "${CMAKE_CURRENT_SOURCE_DIR}/alc/backends/sdl3.cpp")
endif()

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

if(XRAY_BUILD_PORTABLE_WINDOWS)
    target_link_libraries(OpenAL32 PRIVATE ${XRAY_SDL3_TARGET})
else()
    target_link_libraries(OpenAL32
        PUBLIC
            winmm
            dsound
            avrt
            mmdevapi
    )
endif()
