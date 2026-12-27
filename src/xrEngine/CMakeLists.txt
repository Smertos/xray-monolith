xray_collect_vcxproj_sources(xrEngine_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/xrEngine.vcxproj"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

# The checked-in Visual Studio project compiles the neutral runtime directly
# for legacy solution builds. CMake owns those implementations through their
# dedicated targets.
list(REMOVE_ITEM xrEngine_sources
    "${XRAY_SOURCE_DIR}/xrInputSystem/InputDispatcher.cpp"
    "${XRAY_SOURCE_DIR}/xrInputSystem/InputSystem.cpp"
    "${XRAY_SOURCE_DIR}/xrInputSystem/LegacyTextEncoding.cpp"
    "${XRAY_SOURCE_DIR}/xrPlatformRuntime/PlatformRuntime.cpp"
    "${XRAY_SOURCE_DIR}/xrEngine/Platform/SdlPlatformRuntime.cpp"
    "${XRAY_SOURCE_DIR}/xrEngine/Platform/SdlKeyboardTranslation.cpp"
)

if(XRAY_PORTABLE)
    # Discord's checked-in SDK wrapper exposes Win32 message and DXGI types and
    # is paired with a Windows-only prebuilt library. Native builds keep the
    # engine-facing presence state but compile no Discord SDK implementation.
    list(FILTER xrEngine_sources EXCLUDE REGEX "/3rd party/discord/")
    list(REMOVE_ITEM xrEngine_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/Device_wndproc.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/MonitorList.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Text_Console.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/Text_Console_WndProc.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tntQAVI.cpp"
    )
    list(APPEND xrEngine_sources "${CMAKE_CURRENT_SOURCE_DIR}/MonitorList_posix.cpp")
    if(XRAY_BUILD_PORTABLE_WINDOWS)
        enable_language(RC)
        list(APPEND xrEngine_sources "${CMAKE_CURRENT_SOURCE_DIR}/portable_windows.rc")
    endif()
endif()

add_executable(xrEngine ${xrEngine_sources})
if(WIN32)
    set_target_properties(xrEngine PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

xray_apply_target_defaults(xrEngine)
xray_set_output_name_for_variant(xrEngine)
xray_target_pch(xrEngine "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.h" "${CMAKE_CURRENT_SOURCE_DIR}/stdafx.cpp")
xray_target_resources(xrEngine "${CMAKE_CURRENT_SOURCE_DIR}/resource.rc")

target_compile_definitions(xrEngine PRIVATE ENGINE_BUILD AL_LIBTYPE_STATIC)

if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    target_compile_definitions(xrEngine PRIVATE STATIC_RENDERER_R5)
else()
    target_compile_definitions(xrEngine PRIVATE STATIC_RENDERER_R4)
endif()

target_include_directories(xrEngine
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}"
        "${XRAY_SOURCE_DIR}/Include"
        "${XRAY_SOURCE_DIR}/xrCore"
        "${XRAY_SOURCE_DIR}/xrCDB"
        "${XRAY_SOURCE_DIR}/xrCPU_Pipe"
        "${XRAY_SOURCE_DIR}/xrNetServer"
        "${XRAY_SOURCE_DIR}/xrParticles"
        "${XRAY_SOURCE_DIR}/xrPhysics"
        "${XRAY_SOURCE_DIR}/xrSound"
        "${XRAY_SOURCE_DIR}/xrXMLParser"
        "${XRAY_SOURCE_DIR}/xrGame"
        "${XRAY_SOURCE_DIR}/Layers/xrAPI"
        "${XRAY_SOURCE_DIR}/Layers/xrRender"
        "${XRAY_SOURCE_DIR}/3rd party/imgui"
        "${XRAY_SOURCE_DIR}/3rd party/luajit-2/src"
        "${XRAY_SOURCE_DIR}/3rd party/luabind"
        "${XRAY_SOURCE_DIR}/3rd party/giflib"
        "${XRAY_SOURCE_DIR}/3rd party/OpenAL-new/include"
        "${XRAY_SDK_DIR}/include"
        "${XRAY_SDK_DIR}/include/ogg"
        "${XRAY_SDK_DIR}/include/theora"
        "${XRAY_SDK_DIR}/include/vorbis"
)

if(NOT XRAY_PORTABLE)
    target_include_directories(xrEngine PRIVATE
        "${XRAY_SOURCE_DIR}/Layers/xrRenderDX10"
        "${XRAY_SDK_DIR}/include/OpenAutomate"
        "${XRAY_SDK_DIR}/include/dxsdk"
    )
endif()

target_link_libraries(xrEngine
    PRIVATE
        xrSdlPlatformRuntime
        xrPlatformRuntime
        xrInputSystem
        xrGame
        xrPhysics
        xrSound
        xrParticles
        xrNetServer
        xrXMLParser
        xrCPU_Pipe
        xrCDB
        xrAPI
        xrCore
        lua_extensions
        crypto
        CxImage
        luabind
        lua51
        imgui
        ode
        OpenAL32
        libogg_static
        libvorbis_static
        libvorbisfile_static
        libtheora_static
        giflib
)

if(NOT XRAY_PORTABLE)
    target_link_libraries(xrEngine PRIVATE
        ${XRAY_DEFAULT_IMPORT_TARGETS}
        xray_import_d3d10
        d3dx11
        "${XRAY_SDK_DIR}/libraries/x64/DxErr.lib"
        "${XRAY_SDK_DIR}/libraries/x64/discord_game_sdk.lib"
        ReShadeCompat
        cfgmgr32
    )
endif()

if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    target_include_directories(xrEngine PRIVATE "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R5")
    target_link_libraries(xrEngine PRIVATE xrRenderPC_R5)
    xray_stage_dxc_runtime(xrEngine)
else()
    target_include_directories(xrEngine PRIVATE "${XRAY_SOURCE_DIR}/Layers/xrRenderPC_R4")
    target_link_libraries(xrEngine PRIVATE
        xrRender_R4
        "${XRAY_SDK_DIR}/libraries/x64/d3dx9.lib"
    )
endif()

if(XRAY_ENABLE_PROFILER)
    target_link_libraries(xrEngine PRIVATE OptickCore)
endif()

xray_stage_runtime_dlls(xrEngine)

xray_target_unity(xrEngine 24 SKIP perlin.cpp xrImage_Resampler.cpp XR_IOConsole.cpp)

if(XRAY_BUILD_PORTABLE_WINDOWS)
    add_custom_command(TARGET xrEngine POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:xrEngine>
        COMMENT "Staging SDL3.dll beside $<TARGET_FILE_NAME:xrEngine>"
        VERBATIM
    )
    # toolchain/windows/build.py reads the map to check the unwind data.
    target_link_options(xrEngine PRIVATE "-Wl,-Map=$<TARGET_FILE_DIR:xrEngine>/$<TARGET_FILE_BASE_NAME:xrEngine>.map")
endif()
