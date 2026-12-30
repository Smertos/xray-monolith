# Source-level native R5 boundaries complement the configure-time target-closure
# checks in CMakeLists.txt. Only explicit first-party boundary files are scanned;
# legacy R4 remains present elsewhere and is deliberately out of this closure.
if(NOT DEFINED XRAY_REPOSITORY_ROOT)
    message(FATAL_ERROR "XRAY_REPOSITORY_ROOT must name the repository root")
endif()

set(source_root "${XRAY_REPOSITORY_ROOT}/src")

function(read_required relative_path output)
    set(path "${source_root}/${relative_path}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "Native R5 contract source is missing: src/${relative_path}")
    endif()
    file(READ "${path}" contents)
    set(${output} "${contents}" PARENT_SCOPE)
endfunction()

function(slice_between output source_variable start_marker end_marker description)
    set(source "${${source_variable}}")
    string(FIND "${source}" "${start_marker}" start_offset)
    if(start_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section start: ${description}")
    endif()
    string(SUBSTRING "${source}" ${start_offset} -1 from_start)
    string(FIND "${from_start}" "${end_marker}" end_offset)
    if(end_offset EQUAL -1)
        message(FATAL_ERROR "Missing source section end: ${description}")
    endif()
    string(SUBSTRING "${from_start}" 0 ${end_offset} section)
    set(${output} "${section}" PARENT_SCOPE)
endfunction()

function(require_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if(matched STREQUAL "")
        message(FATAL_ERROR "Missing native R5 source invariant: ${description}")
    endif()
endfunction()

function(forbid_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if(NOT matched STREQUAL "")
        message(FATAL_ERROR "Forbidden native R5 source invariant: ${description}: ${matched}")
    endif()
endfunction()

function(require_exact_target_sources source_variable target_name target_kind)
    if(target_kind STREQUAL "STATIC_LIBRARY")
        set(declaration_start "add_library(${target_name}")
    elseif(target_kind STREQUAL "EXECUTABLE")
        set(declaration_start "add_executable(${target_name}")
    else()
        message(FATAL_ERROR "Unsupported native R5 target kind in source contract: ${target_kind}")
    endif()

    set(source "${${source_variable}}")
    string(FIND "${source}" "${declaration_start}" declaration_offset)
    if(declaration_offset EQUAL -1)
        message(FATAL_ERROR "Missing native R5 target declaration: ${target_name}")
    endif()
    string(SUBSTRING "${source}" ${declaration_offset} -1 declaration_and_after)
    string(FIND "${declaration_and_after}" ")" declaration_end)
    if(declaration_end EQUAL -1)
        message(FATAL_ERROR "Unterminated native R5 target declaration: ${target_name}")
    endif()
    string(LENGTH "${declaration_start}" declaration_start_length)
    math(EXPR declaration_body_length "${declaration_end} - ${declaration_start_length}")
    string(SUBSTRING "${declaration_and_after}" ${declaration_start_length}
        ${declaration_body_length} declaration_body)
    string(REGEX REPLACE "#[^\r\n]*" "" declaration_body "${declaration_body}")
    string(REGEX REPLACE "[ \t\r\n]+" ";" actual_sources "${declaration_body}")
    list(FILTER actual_sources EXCLUDE REGEX "^$")

    if(target_kind STREQUAL "STATIC_LIBRARY")
        list(POP_FRONT actual_sources declared_library_kind)
        if(NOT declared_library_kind STREQUAL "STATIC")
            message(FATAL_ERROR
                "Native R5 target must remain an explicit static library: ${target_name}; got: ${declared_library_kind}")
        endif()
    endif()

    set(expected_sources ${ARGN})
    list(SORT actual_sources)
    list(SORT expected_sources)
    if(NOT "${actual_sources}" STREQUAL "${expected_sources}")
        message(FATAL_ERROR
            "Native R5 production source declaration changed on ${target_name}. "
            "Expected: ${expected_sources}; actual: ${actual_sources}")
    endif()
endfunction()

set(forbidden_win32_library_pattern
    "(^|[^a-z0-9_])(-l)?(lib)?(advapi32|bcrypt|comctl32|comdlg32|crypt32|dbghelp|gdi32|imm32|kernel32|ntdll|ole32|oleaut32|psapi|rpcrt4|secur32|setupapi|shell32|shlwapi|user32|userenv|winmm|winspool|ws2_32)(\\.lib|\\.a)?([^a-z0-9_]|$)")
set(forbidden_nvidia_library_pattern
    "(^|[^a-z0-9_])(-l)?(lib)?(nvapi(64)?|nvml|nvcuda|nvidia([-_][a-z0-9_-]+)?)(\\.lib|\\.a|\\.so(\\.[0-9]+)*)?([^a-z0-9_]|$)")

function(forbid_direct_native_dependencies source_variable target_name)
    string(TOLOWER "${${source_variable}}" lower_source)
    string(TOLOWER "${target_name}" lower_target_name)
    foreach(dependency_pattern IN ITEMS
        forbidden_win32_library_pattern
        forbidden_nvidia_library_pattern
    )
        string(REGEX MATCH
            "target_link_(libraries|options)\\([ \t\r\n]*${lower_target_name}[^)]*${${dependency_pattern}}"
            matched "${lower_source}")
        if(NOT matched STREQUAL "")
            message(FATAL_ERROR
                "Native R5 target directly declares a forbidden Win32/NVIDIA dependency on ${target_name}: ${matched}")
        endif()
    endforeach()
endfunction()

read_required("Layers/xrRenderPC_R5/CMakeLists.txt" r5_cmake)
read_required("xrSdlPlatformRuntime/CMakeLists.txt" sdl_runtime_cmake)
read_required("xrPlatformRuntime/CMakeLists.txt" platform_cmake)
read_required("xrR5LinuxTracer/CMakeLists.txt" tracer_cmake)
read_required("Layers/CMakeLists.txt" layers_cmake)
read_required("Layers/xrRenderPC_R5/R5VulkanCore.h" core_header)
read_required("Layers/xrRenderPC_R5/R5VulkanCore.cpp" core_source)
read_required("Layers/xrRenderPC_R5/R5VulkanMemory.cpp" memory_source)
read_required("Layers/xrRenderPC_R5/R5RenderGraphVulkanLayout.cpp" graph_vulkan_source)
read_required("Layers/xrRenderPC_R5/R5FrameResources.cpp" frame_resources_source)
read_required("Layers/xrRenderPC_R5/R5RenderDeviceRender.cpp" render_device_source)
read_required("xrEngine/Platform/SdlPlatformRuntime.cpp" sdl_platform_source)
read_required("xrR5LinuxTracer/main.cpp" tracer_source)
read_required("xrPlatformRuntime/PlatformRuntime.h" platform_header)
read_required("xrPlatformRuntime/PlatformRuntimeBackend.h" platform_backend_header)
read_required("xrPlatformRuntime/PlatformRuntime.cpp" platform_source)
file(READ "${XRAY_REPOSITORY_ROOT}/cmake/XRayVulkan.cmake" vulkan_cmake)

set(core_sources "${core_header}\n${core_source}")
set(r5_memory_owners "${core_source}\n${graph_vulkan_source}\n${frame_resources_source}")
set(native_sources "${core_sources}\n${tracer_source}")
set(platform_sources "${platform_header}\n${platform_backend_header}\n${platform_source}")

# The core and tracer may consume Vulkan, but not R4, DirectX, engine/game
# headers, or the engine-facing R5 render-device adapter.
set(forbidden_native_include
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*(xrCore|xrEngine|xrGame|xrRenderPC_R4|R5RenderDeviceRender)[^>\"\n]*[>\"]")
forbid_regex(native_sources "${forbidden_native_include}"
    "core/tracer include of xrCore, xrEngine, xrGame, R4, or R5RenderDeviceRender")
forbid_regex(native_sources
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*(d3d(9|10|11|12|compiler)[^/\"<>]*|dxgi[^/\"<>]*|d3dx[^/\"<>]*|dinput[^/\"<>]*|dsound[^/\"<>]*|xinput[^/\"<>]*|xaudio2[^/\"<>]*)\\.[Hh][>\"]"
    "core/tracer DirectX header include")
forbid_regex(native_sources
    "(^|[^A-Za-z0-9_])(ID3D[A-Za-z0-9_]*|D3D(9|10|11|12)_[A-Za-z0-9_]*|DXGI_[A-Za-z0-9_]*|D3DX[A-Za-z0-9_]*|IDirectInput[A-Za-z0-9_]*|IXAudio2[A-Za-z0-9_]*)([^A-Za-z0-9_]|$)"
    "core/tracer DirectX symbol")
forbid_regex(native_sources
    "(^|[^A-Za-z0-9_])(R5RenderDeviceRender|R4RenderDeviceRender|xrRender_R4)([^A-Za-z0-9_]|$)"
    "native source use of an engine adapter or R4 target identity")
forbid_regex(core_sources
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"](windows|windef|winbase|winuser)\\.[Hh][>\"]|(^|[^A-Za-z0-9_])(HWND|HINSTANCE|HMODULE|HMONITOR|HANDLE|BOOL|LPCSTR|WPARAM|LPARAM)([^A-Za-z0-9_]|$)"
    "Win32 header or type in R5VulkanCore")
forbid_regex(core_sources
    "(^|[^A-Za-z0-9_])(vendorID|0x10[Dd][Ee])([^A-Za-z0-9_]|$)"
    "vendor-specific device-selection branch in R5VulkanCore")
require_regex(core_header
    "VK_HEADER_VERSION[ 	]*<[ 	]*321[ 	\r\n]+#[ 	]*error[ 	]+\"XRAY R5 requires Vulkan headers 1\\.4\\.321 or newer\""
    "Vulkan-Headers 1.4.321 compatibility floor and diagnostic")
require_regex(vulkan_cmake "3rd party/vulkan-headers/include"
    "vendored Vulkan-Headers include root")
require_regex(vulkan_cmake "3rd party/volk"
    "vendored Volk source root")
require_regex(vulkan_cmake "3rd party/vulkan-memory-allocator/include"
    "vendored Vulkan Memory Allocator include root")
require_regex(memory_source "vmaCreateAllocator[ \t\r\n]*\\("
    "R5 VMA allocator creation")
forbid_regex(r5_memory_owners
    "vk(AllocateMemory|FreeMemory|BindBufferMemory|BindImageMemory)[ \t\r\n]*\\("
    "raw Vulkan device-memory ownership outside R5VulkanMemory")
require_regex(vulkan_cmake "VK_NO_PROTOTYPES"
    "Vulkan prototypes disabled for Volk dispatch")
require_regex(core_source
    "make_unique<R5RenderGraphVulkanLayoutOwner>"
    "render-graph Vulkan layout owner construction")
require_regex(core_source
    "notify_frame_fence_completed[ \t\r\n]*\\([ \t\r\n]*frame_index_"
    "render-graph retirement after frame-fence completion")
require_regex(core_source
    "notify_frame_submitted[ \t\r\n]*\\([ \t\r\n]*frame_index_"
    "render-graph generation tracking after queue submission")
require_regex(render_device_source
    "r5/rendergraphs/bootstrap\\.json"
    "production bootstrap render-graph VFS identity")
require_regex(render_device_source
    "stage_reload[ \t\r\n]*\\(BootstrapRenderGraph"
    "production render-graph transactional staging")
require_regex(render_device_source
    "publish_pending_at_frame_boundary[ \t\r\n]*\\("
    "production render-graph frame-boundary publication")
forbid_regex(r5_cmake "find_package\\([ \t\r\n]*Vulkan"
    "system Vulkan package discovery")
forbid_regex(r5_cmake "Vulkan::Vulkan"
    "system Vulkan loader target")
require_regex(r5_cmake "xray::vulkan_headers"
    "vendored Vulkan-Headers target")
require_regex(r5_cmake "xray::volk"
    "vendored Volk target")
require_regex(core_header "PFN_vkGetInstanceProcAddr[ \t\r\n]+get_instance_proc_addr"
    "surface provider loader entry-point seam")
require_regex(sdl_platform_source "SDL_Vulkan_GetVkGetInstanceProcAddr[ \t\r\n]*\\("
    "SDL-owned Vulkan loader query")
require_regex(core_source "volkInitializeCustom[ \t\r\n]*\\("
    "custom Volk initialization")
require_regex(core_source "volkLoadInstance[ \t\r\n]*\\("
    "Volk instance dispatch loading")
require_regex(core_source "volkLoadDevice[ \t\r\n]*\\("
    "Volk device dispatch loading")

# SDL is owned by the platform adapter. The reusable Vulkan core must remain
# surface-provider based and contain no SDL include or identifier.
forbid_regex(core_sources
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*SDL(3)?[/_][^>\"\n]*[>\"]"
    "SDL header include in R5VulkanCore")
forbid_regex(core_sources
    "(^|[^A-Za-z0-9_])SDL_[A-Za-z0-9_]+([^A-Za-z0-9_]|$)"
    "SDL symbol in R5VulkanCore")

# The neutral runtime may expose a renderer-neutral Vulkan capability enum, but
# it must not expose Vulkan headers, handles, functions, constants, or PFN types.
forbid_regex(platform_sources
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*vulkan(/vulkan)?\\.[Hh][>\"]"
    "Vulkan header include in xrPlatformRuntime")
forbid_regex(platform_sources
    "(^|[^A-Za-z0-9_])(Vk[A-Z][A-Za-z0-9_]*|PFN_vk[A-Za-z0-9_]*|vk[A-Z][A-Za-z0-9_]*|VK_[A-Z0-9_]+)([^A-Za-z0-9_]|$)"
    "Vulkan symbol in xrPlatformRuntime")

# Inspect only the reusable core target section in the renderer CMake. The
# native executable owns a separate, explicit target file.
slice_between(core_target r5_cmake
    "add_library(xrRenderPC_R5Core" "add_library(xrRenderPC_R5 STATIC" "R5 core target")

require_exact_target_sources(r5_cmake xrRenderPC_R5Core STATIC_LIBRARY
    R5BenchmarkPlan.cpp
    R5BenchmarkPlan.h
    R5CanonicalGeometryArena.cpp
    R5CanonicalGeometryArena.h
    R5CaptureReadback.cpp
    R5CaptureReadback.h
    R5FrameCapture.cpp
    R5FrameCapture.h
    R5DdsImage.cpp
    R5DdsImage.h
    R5DrawPacket.h
    R5GameplayScene.cpp
    R5GameplayScene.h
    R5InputPacer.h
    R5Occlusion.cpp
    R5Occlusion.h
    R5OrderedDraws.h
    R5PipelineCacheFile.cpp
    R5PipelineCacheFile.h
    R5RainMaps.cpp
    R5RainMaps.h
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
    R5RenderGraphResources.cpp
    R5RenderGraphResources.h
    R5RenderGraphRendering.cpp
    R5RenderGraphRendering.h
    R5RenderGraphSynchronization.cpp
    R5RenderGraphSynchronization.h
    R5SampledImageStreaming.cpp
    R5SampledImageStreaming.h
    R5SystemMemory.cpp
    R5SavePicture.cpp
    R5SavePicture.h
    R5RenderGraphVulkanLayout.cpp
    R5RenderGraphVulkanLayout.h
    R5RenderGraphRuntime.cpp
    R5RenderGraphRuntime.h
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
    R5ShorterIndices.cpp
    R5ShorterIndices.h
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
require_exact_target_sources(sdl_runtime_cmake xrSdlPlatformRuntime STATIC_LIBRARY
    ../xrEngine/Platform/SdlCursorPolicy.h
    ../xrEngine/Platform/SdlKeyboardTranslation.cpp
    ../xrEngine/Platform/SdlKeyboardTranslation.h
    ../xrEngine/Platform/SdlMouseTranslation.h
    ../xrEngine/Platform/SdlPlatformRuntime.cpp
    ../xrEngine/Platform/SdlPlatformRuntime.h
    ../xrEngine/Platform/SdlVulkanBridge.h
)
require_exact_target_sources(platform_cmake xrPlatformRuntime STATIC_LIBRARY
    PlatformRuntime.cpp
    PlatformRuntime.h
    PlatformRuntimeBackend.h
)
require_exact_target_sources(tracer_cmake xray_r5_linux_tracer EXECUTABLE
    main.cpp
)

forbid_direct_native_dependencies(r5_cmake xrRenderPC_R5Core)
forbid_direct_native_dependencies(sdl_runtime_cmake xrSdlPlatformRuntime)
forbid_direct_native_dependencies(platform_cmake xrPlatformRuntime)
forbid_direct_native_dependencies(tracer_cmake xray_r5_linux_tracer)

require_regex(core_target
    "add_library\\([ \t\r\n]*xrRenderPC_R5Core[ \t\r\n]+STATIC"
    "xrRenderPC_R5Core is a static library")
require_regex(tracer_cmake
    "add_executable\\([ \t\r\n]*xray_r5_linux_tracer([ \t\r\n]|\\))"
    "native R5 tracer executable exists")
require_regex(tracer_cmake
    "target_link_libraries\\([ \t\r\n]*xray_r5_linux_tracer[^)]*xrRenderPC_R5Core[^)]*xrSdlPlatformRuntime"
    "native tracer links the reusable core and SDL platform adapter")

set(forbidden_target_dependency
    "(^|[^A-Za-z0-9_])(xrRender_R4|xrRenderPC_R4|xrCore|xrEngine|xrGame|xray_import_d3d10|xray_import_d3d11|xray_import_d3dcompiler|xray_import_dxgi|xray_import_dxguid|d3d10|d3d11|d3d12|d3dcompiler(_46|_47)?|dxgi|dxguid)([^A-Za-z0-9_]|$)")
forbid_regex(core_target "${forbidden_target_dependency}" "forbidden core target dependency")
forbid_regex(tracer_cmake "${forbidden_target_dependency}" "forbidden native tracer dependency")
forbid_regex(core_target "(^|[/\"])dxsdk([/\"]|$)" "DXSDK include path in the R5 core target")
forbid_regex(tracer_cmake "(^|[/\"])dxsdk([/\"]|$)" "DXSDK include path in the native tracer target")
forbid_regex(tracer_cmake
    "(^|[^A-Za-z0-9_])R5RenderDeviceRender(\\.(cpp|h))?([^A-Za-z0-9_]|$)"
    "R5RenderDeviceRender in the native target")
forbid_regex(tracer_cmake
    "add_executable\\([ \t\r\n]*xray_r5_linux_tracer[ \t\r\n]+WIN32([^A-Za-z0-9_]|$)|WIN32_EXECUTABLE[ \t\r\n]+(ON|TRUE|1)"
    "PE/Win32 native tracer target shape")

# The SDL adapter can remain physically under xrEngine/Platform during this
# bounded slice, but its target must not depend on the engine/game libraries or
# add their broad include roots to compile the native closure.
forbid_regex(sdl_runtime_cmake
    "target_link_libraries\\([ \t\r\n]*xrSdlPlatformRuntime[^)]*(^|[^A-Za-z0-9_])(xrCore|xrEngine|xrGame|xrRender_R4)([^A-Za-z0-9_]|$)"
    "engine/game/R4 link edge on xrSdlPlatformRuntime")
forbid_regex(sdl_runtime_cmake
    "target_include_directories\\([ \t\r\n]*xrSdlPlatformRuntime[^)]*\\$\\{XRAY_SOURCE_DIR\\}/(xrCore|xrEngine|xrGame)([ \t\r\n\"]|$)"
    "broad engine/game include root on xrSdlPlatformRuntime")

# Preserved R4 remains selected only outside the r5-vulkan branch; this positive
# marker prevents the native contract from being satisfied by deleting R4.
require_regex(layers_cmake
    "if\\(XRAY_BUILD_VARIANT STREQUAL \"r5-vulkan\"\\)[ \t\r\n]*add_subdirectory\\(xrRenderPC_R5\\)[ \t\r\n]*elseif\\(XRAY_BUILD_WINDOWS_DX11\\)[ \t\r\n]*add_subdirectory\\(xrRenderPC_R4\\)"
    "R4 remains available for Windows DX11 while R5 is selected separately")

# The game must ask the renderer what it can do. Lists of these flags left R5 out,
# and campfires gave no light.
file(GLOB_RECURSE game_sources "${XRAY_REPOSITORY_ROOT}/src/xrGame/*.cpp" "${XRAY_REPOSITORY_ROOT}/src/xrGame/*.h")
foreach(game_source IN LISTS game_sources)
    file(STRINGS "${game_source}" renderer_flags REGEX "(^|[^A-Za-z0-9_])rsR[234]([^A-Za-z0-9_]|$)")
    if(renderer_flags)
        message(FATAL_ERROR "The game must not test the flags of single renderers: ${game_source}: ${renderer_flags}")
    endif()
endforeach()

message(STATUS "Native R5 source contract passed")
