# Configure-time target checks complement the source contract below. They inspect
# the targets CMake actually created instead of inferring the native closure from
# source text alone.
if(NOT XRAY_BUILD_NATIVE_LINUX OR NOT XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    message(FATAL_ERROR "The native R5 contract must run in the native Linux r5-vulkan configuration")
endif()
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR WIN32)
    message(FATAL_ERROR "Native R5 must configure as a Linux target, not a PE/Win32 target")
endif()
if(CMAKE_EXECUTABLE_SUFFIX STREQUAL ".exe")
    message(FATAL_ERROR "Native R5 must not use the PE .exe target suffix")
endif()
if(NOT XRAY_PLATFORM_FAMILY STREQUAL "linux-vulkan")
    message(FATAL_ERROR "Native R5 must use the linux-vulkan platform family; got: ${XRAY_PLATFORM_FAMILY}")
endif()

foreach(required_target IN ITEMS
    xrRenderPC_R5Core
    xrSdlPlatformRuntime
    xrPlatformRuntime
    xray_r5_linux_tracer
    xray_vulkan_headers
    xray_volk
)
    if(NOT TARGET ${required_target})
        message(FATAL_ERROR "Native R5 target is missing: ${required_target}")
    endif()
endforeach()

function(check_exact_first_party_sources target_name)
    get_target_property(target_source_dir ${target_name} SOURCE_DIR)
    get_target_property(target_sources ${target_name} SOURCES)
    if(NOT target_sources)
        message(FATAL_ERROR "Native R5 target has no production sources: ${target_name}")
    endif()

    set(normalized_sources)
    foreach(source IN LISTS target_sources)
        if(source MATCHES "\\$<")
            message(FATAL_ERROR
                "Native R5 target has a generated or conditional source outside its explicit allowlist on ${target_name}: ${source}")
        endif()
        get_filename_component(source_absolute "${source}" ABSOLUTE BASE_DIR "${target_source_dir}")
        file(RELATIVE_PATH normalized_source "${target_source_dir}" "${source_absolute}")
        string(REPLACE "\\" "/" normalized_source "${normalized_source}")
        list(APPEND normalized_sources "${normalized_source}")
    endforeach()

    set(expected_sources ${ARGN})
    list(SORT normalized_sources)
    list(SORT expected_sources)
    if(NOT "${normalized_sources}" STREQUAL "${expected_sources}")
        message(FATAL_ERROR
            "Native R5 production source set changed on ${target_name}. "
            "Expected: ${expected_sources}; actual: ${normalized_sources}")
    endif()
endfunction()

check_exact_first_party_sources(xrRenderPC_R5Core
    R5CanonicalGeometryArena.cpp
    R5CanonicalGeometryArena.h
    R5DdsImage.cpp
    R5DdsImage.h
    R5DrawPacket.h
    R5GameplayScene.cpp
    R5GameplayScene.h
    R5OrderedDraws.h
    R5PipelineCacheFile.cpp
    R5PipelineCacheFile.h
    R5Wallmarks.h
    R5FrameEnvironment.cpp
    R5FrameEnvironment.h
    R5FrameRecipe.cpp
    R5FrameRecipe.h
    R5RenderGraph.cpp
    R5RenderGraph.h
    R5RenderGraphExecution.cpp
    R5RenderGraphExecution.h
    R5RenderGraphLayout.cpp
    R5RenderGraphLayout.h
    R5RenderGraphVulkanLayout.cpp
    R5RenderGraphVulkanLayout.h
    R5RenderGraphRuntime.cpp
    R5RenderGraphRuntime.h
    R5RenderGraphResources.cpp
    R5RenderGraphResources.h
    R5RenderGraphRendering.cpp
    R5RenderGraphRendering.h
    R5RenderGraphSynchronization.cpp
    R5RenderGraphSynchronization.h
    R5SampledImageStreaming.cpp
    R5SampledImageStreaming.h
    R5SavePicture.cpp
    R5SavePicture.h
    R5RenderGraphShaderCompiler.cpp
    R5RenderGraphShaderCompiler.h
    R5RenderGraphShaderContract.cpp
    R5RenderGraphShaderContract.h
    R5FrameResources.cpp
    R5FrameResources.h
    R5SurfaceContract.cpp
    R5SurfaceContract.h
    R5LightWorld.cpp
    R5LightWorld.h
    R5SpotShadowAtlas.cpp
    R5SpotShadowAtlas.h
    R5SunCascades.cpp
    R5SunCascades.h
    R5VulkanCore.cpp
    R5VulkanCore.h
    R5VulkanMemory.cpp
    R5VulkanMemory.h
    Shaders/canonical_deffer_base_flat.frag.hlsl
    Shaders/canonical_deffer_base_flat.frag.spv
    Shaders/canonical_deffer_base_flat.frag.spv.inc
    Shaders/canonical_deffer_base_flat.provenance.json
    Shaders/canonical_deffer_base_flat.vert.hlsl
    Shaders/canonical_deffer_base_flat.vert.spv
    Shaders/canonical_deffer_base_flat.vert.spv.inc
    Shaders/canonical_deffer_base_lmh_flat.frag.hlsl
    Shaders/canonical_deffer_base_lmh_flat.frag.spv
    Shaders/canonical_deffer_base_lmh_flat.frag.spv.inc
    Shaders/canonical_deffer_base_lmh_flat.provenance.json
    Shaders/canonical_deffer_base_lmh_flat.vert.hlsl
    Shaders/canonical_deffer_base_lmh_flat.vert.spv
    Shaders/canonical_deffer_base_lmh_flat.vert.spv.inc
    Shaders/bootstrap_noncanonical_sampled_opaque.frag
    Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv
    Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv.inc
    Shaders/bootstrap_noncanonical_sampled_opaque.provenance.json
    Shaders/bootstrap_noncanonical_sampled_opaque.vert
    Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv
    Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv.inc
    Shaders/bootstrap_position_color.frag
    Shaders/bootstrap_position_color.frag.spv
    Shaders/bootstrap_position_color.frag.spv.inc
    Shaders/bootstrap_position_color.provenance.json
    Shaders/bootstrap_position_color.vert
    Shaders/bootstrap_position_color.vert.spv
    Shaders/bootstrap_position_color.vert.spv.inc
    Shaders/bootstrap_ui.frag
    Shaders/bootstrap_ui.frag.spv
    Shaders/bootstrap_ui.frag.spv.inc
    Shaders/bootstrap_ui.provenance.json
    Shaders/bootstrap_ui.vert
    Shaders/bootstrap_ui.vert.spv
    Shaders/bootstrap_ui.vert.spv.inc
)
check_exact_first_party_sources(xrSdlPlatformRuntime
    ../xrEngine/Platform/SdlCursorPolicy.h
    ../xrEngine/Platform/SdlKeyboardTranslation.cpp
    ../xrEngine/Platform/SdlKeyboardTranslation.h
    ../xrEngine/Platform/SdlMouseTranslation.h
    ../xrEngine/Platform/SdlPlatformRuntime.cpp
    ../xrEngine/Platform/SdlPlatformRuntime.h
    ../xrEngine/Platform/SdlVulkanBridge.h
)
check_exact_first_party_sources(xrPlatformRuntime
    PlatformRuntime.cpp
    PlatformRuntime.h
    PlatformRuntimeBackend.h
)
check_exact_first_party_sources(xray_r5_linux_tracer
    main.cpp
)

get_target_property(r5_core_type xrRenderPC_R5Core TYPE)
if(NOT r5_core_type STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "xrRenderPC_R5Core must be a static library; got: ${r5_core_type}")
endif()
get_target_property(r5_core_definitions xrRenderPC_R5Core COMPILE_DEFINITIONS)
if(NOT "XRAY_R5_V1" IN_LIST r5_core_definitions)
    message(FATAL_ERROR "xrRenderPC_R5Core must compile the explicit XRAY_R5_V1 capability contract")
endif()
get_target_property(r5_tracer_type xray_r5_linux_tracer TYPE)
if(NOT r5_tracer_type STREQUAL "EXECUTABLE")
    message(FATAL_ERROR "xray_r5_linux_tracer must be an executable; got: ${r5_tracer_type}")
endif()
get_target_property(r5_tracer_win32 xray_r5_linux_tracer WIN32_EXECUTABLE)
if(r5_tracer_win32)
    message(FATAL_ERROR "xray_r5_linux_tracer must not use the Win32 executable subsystem")
endif()

set(forbidden_targets
    xrRender_R4
    xrRenderPC_R4
    xrCore
    xrEngine
    xrGame
    xray_import_d3d10
    xray_import_d3d11
    xray_import_d3dcompiler
    xray_import_dxgi
    xray_import_dxguid
)
set(forbidden_raw_links
    d3d9
    d3d10
    d3d11
    d3d12
    d3dcompiler
    d3dcompiler_46
    d3dcompiler_47
    d3dx9
    d3dx10
    d3dx11
    dinput8
    dsound
    dxgi
    dxguid
    xaudio2
    xinput
    xinput9_1_0
)

function(normalize_link_item input output)
    set(item "${input}")
    string(REGEX REPLACE "^\\$<LINK_ONLY:([^>]+)>$" "\\1" item "${item}")
    string(REGEX REPLACE "^\\$<BUILD_INTERFACE:([^>]+)>$" "\\1" item "${item}")
    set(${output} "${item}" PARENT_SCOPE)
endfunction()

set(forbidden_win32_library_pattern
    "(^|[^a-z0-9_])(-l)?(lib)?(advapi32|bcrypt|comctl32|comdlg32|crypt32|dbghelp|gdi32|imm32|kernel32|ntdll|ole32|oleaut32|psapi|rpcrt4|secur32|setupapi|shell32|shlwapi|user32|userenv|winmm|winspool|ws2_32)(\\.lib|\\.a)?([^a-z0-9_]|$)")
set(forbidden_nvidia_library_pattern
    "(^|[^a-z0-9_])(-l)?(lib)?(nvapi(64)?|nvml|nvcuda|nvidia([-_][a-z0-9_-]+)?)(\\.lib|\\.a|\\.so(\\.[0-9]+)*)?([^a-z0-9_]|$)")

function(check_direct_native_dependencies target_name)
    foreach(property IN ITEMS
        LINK_LIBRARIES
        INTERFACE_LINK_LIBRARIES
        LINK_OPTIONS
        INTERFACE_LINK_OPTIONS
    )
        get_target_property(values ${target_name} ${property})
        foreach(value IN LISTS values)
            string(TOLOWER "${value}" lower_value)
            if(lower_value MATCHES "${forbidden_win32_library_pattern}")
                message(FATAL_ERROR
                    "Native R5 target directly carries a generic Win32 dependency in ${property} on ${target_name}: ${value}")
            endif()
            if(lower_value MATCHES "${forbidden_nvidia_library_pattern}")
                message(FATAL_ERROR
                    "Native R5 target directly carries an NVIDIA/NVAPI/NVML dependency in ${property} on ${target_name}: ${value}")
            endif()
        endforeach()
    endforeach()
endfunction()

foreach(first_party_target IN ITEMS xrRenderPC_R5Core xrSdlPlatformRuntime xrPlatformRuntime xray_r5_linux_tracer)
    check_direct_native_dependencies(${first_party_target})
endforeach()

function(check_native_r5_target target_name)
    get_target_property(target_sources ${target_name} SOURCES)
    if(target_sources)
        foreach(source IN LISTS target_sources)
            get_filename_component(source_name "${source}" NAME)
            if(source_name STREQUAL "R5RenderDeviceRender.cpp" OR source_name STREQUAL "R5RenderDeviceRender.h")
                message(FATAL_ERROR "Native R5 closure includes the engine adapter source on ${target_name}: ${source}")
            endif()
            if(source MATCHES "(^|[/\\\\])xrRenderPC_R4([/\\\\]|$)")
                message(FATAL_ERROR "Native R5 closure includes an R4 source on ${target_name}: ${source}")
            endif()
        endforeach()
    endif()

    get_target_property(target_definitions ${target_name} COMPILE_DEFINITIONS)
    get_target_property(target_interface_definitions ${target_name} INTERFACE_COMPILE_DEFINITIONS)
    foreach(definition IN LISTS target_definitions target_interface_definitions)
        if(definition MATCHES "^(WIN32|_WIN32|_WINDOWS)(=|$)")
            message(FATAL_ERROR "Native R5 closure carries a Windows compile definition on ${target_name}: ${definition}")
        endif()
    endforeach()

    get_target_property(target_includes ${target_name} INCLUDE_DIRECTORIES)
    get_target_property(target_interface_includes ${target_name} INTERFACE_INCLUDE_DIRECTORIES)
    foreach(include_dir IN LISTS target_includes target_interface_includes)
        string(REPLACE "\\\\" "/" normalized_include "${include_dir}")
        string(REGEX REPLACE "^\\$<BUILD_INTERFACE:([^>]+)>$" "\\1" normalized_include "${normalized_include}")
        if(normalized_include MATCHES "(^|/)dxsdk(/|$)")
            message(FATAL_ERROR "Native R5 closure carries a DXSDK include directory on ${target_name}: ${include_dir}")
        endif()
        if(normalized_include MATCHES "(^|/)(xrCore|xrGame)(/|$)" OR
            normalized_include MATCHES "(^|/)xrEngine/?$" OR
            normalized_include MATCHES "(^|/)Layers/xrRenderPC_R4(/|$)")
            message(FATAL_ERROR "Native R5 closure carries an engine/game/R4 include directory on ${target_name}: ${include_dir}")
        endif()
    endforeach()

    get_target_property(target_link_options ${target_name} LINK_OPTIONS)
    get_target_property(target_interface_link_options ${target_name} INTERFACE_LINK_OPTIONS)
    foreach(option IN LISTS target_link_options target_interface_link_options)
        string(TOLOWER "${option}" lower_option)
        if(lower_option MATCHES "(^|[,=:])-?mwindows($|[,=:])" OR
            lower_option MATCHES "subsystem[,=:]windows")
            message(FATAL_ERROR "Native R5 closure carries a Win32/PE link option on ${target_name}: ${option}")
        endif()
    endforeach()
endfunction()

set(native_r5_queue xray_r5_linux_tracer)
set(native_r5_visited)
while(native_r5_queue)
    list(POP_FRONT native_r5_queue target_name)
    if(target_name IN_LIST native_r5_visited)
        continue()
    endif()
    list(APPEND native_r5_visited "${target_name}")

    if(target_name IN_LIST forbidden_targets)
        message(FATAL_ERROR "Native R5 target closure reaches forbidden target: ${target_name}")
    endif()
    if(NOT TARGET ${target_name})
        continue()
    endif()

    check_native_r5_target(${target_name})

    get_target_property(target_links ${target_name} LINK_LIBRARIES)
    get_target_property(target_interface_links ${target_name} INTERFACE_LINK_LIBRARIES)
    foreach(raw_link IN LISTS target_links target_interface_links)
        normalize_link_item("${raw_link}" link)
        if(link STREQUAL "" OR link MATCHES "^\\$<")
            continue()
        endif()
        if(link IN_LIST forbidden_targets)
            message(FATAL_ERROR "Native R5 target closure reaches forbidden target from ${target_name}: ${link}")
        endif()
        string(TOLOWER "${link}" lower_link)
        if(lower_link IN_LIST forbidden_raw_links)
            message(FATAL_ERROR "Native R5 target closure reaches a DirectX library from ${target_name}: ${link}")
        endif()
        if(target_name STREQUAL "xrRenderPC_R5Core" AND
            lower_link MATCHES "^(sdl3(::|$)|xray_sdl3)")
            message(FATAL_ERROR "R5VulkanCore must not link SDL directly: ${link}")
        endif()
        if(target_name STREQUAL "xrPlatformRuntime" AND lower_link MATCHES "^vulkan(::|$)")
            message(FATAL_ERROR "Neutral xrPlatformRuntime must not link Vulkan directly: ${link}")
        endif()
        if(lower_link MATCHES "^(vulkan(-1)?|libvulkan([.]so([.][0-9]+)*|[.]a|[.]lib)?)$")
            message(FATAL_ERROR "Native R5 closure links a system Vulkan loader: ${link}")
        endif()
        if(TARGET ${link})
            list(APPEND native_r5_queue "${link}")
        endif()
    endforeach()
endwhile()

foreach(required_closure_target IN ITEMS
    xrRenderPC_R5Core
    xrSdlPlatformRuntime
    xrPlatformRuntime
    xray::vulkan_headers
    xray::volk
)
    if(NOT required_closure_target IN_LIST native_r5_visited)
        message(FATAL_ERROR "Native tracer closure does not reach required target: ${required_closure_target}")
    endif()
endforeach()

add_test(
    NAME xray.native_r5_source_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/NativeR5SourceContract.cmake"
)
