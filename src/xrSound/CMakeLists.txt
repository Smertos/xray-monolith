xray_collect_vcxproj_sources(xrSound_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrSound.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

if(XRAY_PORTABLE)
    list(REMOVE_ITEM xrSound_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/guids.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/NotificationClient.cpp"
    )
endif()

add_library(xrSound STATIC ${xrSound_sources})

xray_apply_target_defaults(xrSound)
xray_target_windows_library_definitions(xrSound XRSOUND_EXPORTS TRUE)
xray_target_pch(xrSound "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")

target_compile_definitions(xrSound PRIVATE AL_LIBTYPE_STATIC)

target_include_directories(xrSound
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrCDB"
        "${XRAY_SOURCE_DIR}/Layers/xrAPI"
        "${XRAY_SOURCE_DIR}/3rd party/OpenAL-new/include"
        "${XRAY_SDK_DIR}/include/ogg"
        "${XRAY_SDK_DIR}/include/vorbis"
)

target_link_libraries(xrSound
    PUBLIC
        xrAPI
        xrCDB
        xrCore
        OpenAL32
        libogg_static
        libvorbis_static
        libvorbisfile_static
)

xray_target_unity(xrSound 0 PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h")
xray_target_core_pch(xrSound)
