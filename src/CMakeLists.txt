add_subdirectory(xrInputContract)
add_subdirectory(xrPlatformRuntime)

if(XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    add_subdirectory(xrShaderCompiler)
endif()

if(XRAY_BUILD_VARIANT STREQUAL "linux-gcc")
    return()
endif()

if(XRAY_BUILD_NATIVE_LINUX)
    add_subdirectory(xrR5LinuxTracer)
endif()

xray_create_core_pch_target()

add_subdirectory(xrInputSystem)
add_subdirectory(xrImageCodec)
add_subdirectory(Layers)
add_subdirectory(xrSdlPlatformRuntime)

add_subdirectory("3rd party/giflib")
if(XRAY_BUILD_NATIVE_LINUX)
    find_package(OpenAL REQUIRED)
    add_library(OpenAL32 INTERFACE)
    target_link_libraries(OpenAL32 INTERFACE OpenAL::OpenAL)
else()
    add_subdirectory("3rd party/OpenAL-new")
endif()
add_subdirectory("3rd party/imgui")
add_subdirectory("${XRAY_SDK_DIR}/include/jpeg" "${CMAKE_BINARY_DIR}/sdk/jpeg")
add_subdirectory("3rd party/luajit-2/src")
add_subdirectory("3rd party/luabind")
add_subdirectory("3rd party/lua-extensions")
add_subdirectory("3rd party/crypto")
add_subdirectory("3rd party/cximage")
add_subdirectory("3rd party/ode/contrib/msvc7/ode_default")
if(NOT XRAY_BUILD_PORTABLE_WINDOWS)
    # The profiler needs the Windows SDK there.
    add_subdirectory("3rd party/optick")
endif()
if(NOT XRAY_PORTABLE)
    add_subdirectory(ReShadeCompat)
endif()
add_subdirectory("${XRAY_SDK_DIR}/include/ogg" "${CMAKE_BINARY_DIR}/sdk/ogg")
add_subdirectory("${XRAY_SDK_DIR}/include/theora" "${CMAKE_BINARY_DIR}/sdk/theora")
add_subdirectory("${XRAY_SDK_DIR}/include/vorbis" "${CMAKE_BINARY_DIR}/sdk/vorbis")
add_subdirectory(xrCore)
add_subdirectory(xrCDB)
add_subdirectory(xrCPU_Pipe)
add_subdirectory(xrXMLParser)
add_subdirectory(xrNetServer)
add_subdirectory(xrParticles)
add_subdirectory(xrSound)
add_subdirectory(xrPhysics)
add_subdirectory(xrGame)
add_subdirectory(xrEngine)

if(XRAY_MODULES)
    add_subdirectory(modules)
    xray_import_modules(
        xrPlatformRuntime xrShaderCompiler xrInputSystem xrAPI
        xrRenderPC_R5ShaderRuntime xrRenderPC_R5Core xrRenderPC_R5 xrSdlPlatformRuntime
        xrCore xrCDB xrCPU_Pipe xrXMLParser xrNetServer xrParticles xrSound xrPhysics
        xrGame xrEngine
    )
endif()
