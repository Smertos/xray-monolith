# Source-level MinGW R5 boundaries complement the configure-time target checks.
# Only the explicit first-party integration, tracer, and branch-selection files
# are scanned; the native R5 contract remains an independent test artifact.
if(NOT DEFINED XRAY_REPOSITORY_ROOT OR XRAY_REPOSITORY_ROOT STREQUAL "")
    message(FATAL_ERROR "XRAY_REPOSITORY_ROOT must name the repository root")
endif()
if(NOT IS_DIRECTORY "${XRAY_REPOSITORY_ROOT}/src")
    message(FATAL_ERROR "XRAY_REPOSITORY_ROOT does not contain src: ${XRAY_REPOSITORY_ROOT}")
endif()

function(read_required relative_path output)
    set(path "${XRAY_REPOSITORY_ROOT}/${relative_path}")
    if(NOT EXISTS "${path}")
        message(FATAL_ERROR "MinGW R5 contract input is missing: ${relative_path}")
    endif()
    file(READ "${path}" contents)
    set(${output} "${contents}" PARENT_SCOPE)
endfunction()

function(require_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if(matched STREQUAL "")
        message(FATAL_ERROR "Missing MinGW R5 source invariant: ${description}")
    endif()
endfunction()

function(forbid_regex source_variable pattern description)
    string(REGEX MATCH "${pattern}" matched "${${source_variable}}")
    if(NOT matched STREQUAL "")
        message(FATAL_ERROR "Forbidden MinGW R5 source invariant: ${description}: ${matched}")
    endif()
endfunction()

function(require_ordered_literals source_variable description)
    set(remaining "${${source_variable}}")
    foreach(literal IN LISTS ARGN)
        string(FIND "${remaining}" "${literal}" offset)
        if(offset EQUAL -1)
            message(FATAL_ERROR "Missing MinGW R5 source invariant: ${description}; expected: ${literal}")
        endif()
        string(LENGTH "${literal}" literal_length)
        math(EXPR next_offset "${offset} + ${literal_length}")
        string(SUBSTRING "${remaining}" ${next_offset} -1 remaining)
    endforeach()
endfunction()

function(strip_cmake_comments source_variable output)
    set(source "${${source_variable}}")
    string(REGEX REPLACE "(^|[\r\n])[ \t]*#[^\r\n]*" "\\1" source "${source}")
    set(${output} "${source}" PARENT_SCOPE)
endfunction()

function(strip_cpp_comments source_variable output)
    set(source "${${source_variable}}")
    string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" source "${source}")
    string(REGEX REPLACE "//[^\r\n]*" "" source "${source}")
    set(${output} "${source}" PARENT_SCOPE)
endfunction()

function(require_exact_executable_source source_variable target_name)
    set(source "${${source_variable}}")
    set(declaration_start "add_executable(${target_name}")
    string(FIND "${source}" "${declaration_start}" declaration_offset)
    if(declaration_offset EQUAL -1)
        message(FATAL_ERROR "Missing MinGW R5 target declaration: ${target_name}")
    endif()
    string(SUBSTRING "${source}" ${declaration_offset} -1 declaration_and_after)
    string(FIND "${declaration_and_after}" ")" declaration_end)
    if(declaration_end EQUAL -1)
        message(FATAL_ERROR "Unterminated MinGW R5 target declaration: ${target_name}")
    endif()
    string(LENGTH "${declaration_start}" declaration_start_length)
    math(EXPR declaration_body_length "${declaration_end} - ${declaration_start_length}")
    string(SUBSTRING "${declaration_and_after}" ${declaration_start_length}
        ${declaration_body_length} declaration_body)
    string(REGEX REPLACE "#[^\r\n]*" "" declaration_body "${declaration_body}")
    string(REGEX REPLACE "[ \t\r\n]+" ";" actual_sources "${declaration_body}")
    list(FILTER actual_sources EXCLUDE REGEX "^$")
    list(SORT actual_sources)
    if(NOT "${actual_sources}" STREQUAL "main.cpp")
        message(FATAL_ERROR
            "MinGW R5 production source declaration changed on ${target_name}. "
            "Expected: main.cpp; actual: ${actual_sources}")
    endif()
endfunction()

read_required("CMakeLists.txt" root_cmake)
read_required("src/CMakeLists.txt" src_cmake)
read_required("src/Layers/CMakeLists.txt" layers_cmake)
read_required("src/xrR5MinGWTracer/CMakeLists.txt" tracer_cmake)
read_required("src/xrR5MinGWTracer/main.cpp" tracer_source)
read_required("src/xrR5LinuxTracer/CMakeLists.txt" native_tracer_cmake)
read_required("tests/native_r5_contract/CMakeLists.txt" native_contract_cmake)
read_required("cmake/XRayVulkan.cmake" vulkan_cmake)
read_required("src/Layers/xrRenderPC_R5/CMakeLists.txt" r5_cmake)
read_required("src/Layers/xrRenderPC_R5/R5VulkanCore.h" core_header)
read_required("src/Layers/xrRenderPC_R5/R5VulkanCore.cpp" core_source)
read_required("src/Layers/xrRenderPC_R5/R5VulkanMemory.cpp" memory_source)
read_required("src/Layers/xrRenderPC_R5/R5RenderGraphVulkanLayout.cpp" graph_vulkan_source)
read_required("src/Layers/xrRenderPC_R5/R5FrameResources.cpp" frame_resources_source)
set(r5_memory_owners "${core_source}\n${graph_vulkan_source}\n${frame_resources_source}")
read_required("src/Layers/xrRenderPC_R5/R5RenderDeviceRender.cpp" render_device_source)
read_required("src/xrEngine/Platform/SdlPlatformRuntime.cpp" sdl_platform_source)

strip_cmake_comments(tracer_cmake tracer_cmake_code)
strip_cpp_comments(tracer_source tracer_source_code)

require_regex(vulkan_cmake "3rd party/vulkan-headers/include"
    "vendored Vulkan-Headers include root")
require_regex(vulkan_cmake "3rd party/volk"
    "vendored Volk source root")
require_regex(vulkan_cmake "VK_NO_PROTOTYPES"
    "Vulkan prototypes disabled for Volk dispatch")
forbid_regex(r5_cmake "find_package\\([ \t\r\n]*Vulkan"
    "system Vulkan package discovery")
forbid_regex(r5_cmake "Vulkan::Vulkan"
    "system Vulkan loader target")
require_regex(r5_cmake "xray::vulkan_headers"
    "vendored Vulkan-Headers target")
require_regex(r5_cmake "xray::volk"
    "vendored Volk target")
require_regex(vulkan_cmake "3rd party/vulkan-memory-allocator/include"
    "vendored Vulkan Memory Allocator include root")
require_regex(memory_source "vmaCreateAllocator[ \t\r\n]*\\("
    "R5 VMA allocator creation")
forbid_regex(r5_memory_owners
    "vk(AllocateMemory|FreeMemory|BindBufferMemory|BindImageMemory)[ \t\r\n]*\\("
    "raw Vulkan device-memory ownership outside R5VulkanMemory")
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

require_exact_executable_source(tracer_cmake_code xray_r5_mingw_tracer)
require_regex(tracer_cmake_code
    "target_link_libraries\\([ \t\r\n]*xray_r5_mingw_tracer[^)]*xrRenderPC_R5Core[^)]*xrSdlPlatformRuntime"
    "MinGW tracer directly links xrRenderPC_R5Core and xrSdlPlatformRuntime")
require_regex(tracer_cmake_code
    "xray_stage_runtime_dlls\\([ \t\r\n]*xray_r5_mingw_tracer[ \t\r\n]+NO_AGGREGATE[ \t\r\n]*\\)"
    "MinGW tracer stages SDL3 and MinGW runtime DLLs")
require_regex(src_cmake
    "if\\(WIN32[ \t\r\n]+AND[ \t\r\n]+MINGW[ \t\r\n]+AND[ \t\r\n]+XRAY_BUILD_MINGW[ \t\r\n]+AND[ \t\r\n]+NOT[ \t\r\n]+XRAY_BUILD_NATIVE_LINUX[ \t\r\n]+AND[ \t\r\n]+XRAY_BUILD_VARIANT[ \t\r\n]+STREQUAL[ \t\r\n]+\"r5-vulkan\"[ \t\r\n]+AND[ \t\r\n]+XRAY_PLATFORM_FAMILY[ \t\r\n]+STREQUAL[ \t\r\n]+\"windows-vulkan\"\\)[ \t\r\n]*add_subdirectory\\(xrR5MinGWTracer\\)"
    "repository integration gates the MinGW tracer to MinGW Windows r5-vulkan")
require_regex(tracer_cmake_code "XRAY_BUILD_MINGW" "target-local MinGW gate")
require_regex(tracer_cmake_code "XRAY_BUILD_NATIVE_LINUX" "target-local native-Linux exclusion")
require_regex(tracer_cmake_code
    "XRAY_BUILD_VARIANT[ \t\r\n]+STREQUAL[ \t\r\n]+\"r5-vulkan\""
    "target-local r5-vulkan gate")
require_regex(tracer_cmake_code
    "set_target_properties\\([ \t\r\n]*xray_r5_mingw_tracer[ \t\r\n]+PROPERTIES[^)]*OUTPUT_NAME[ \t\r\n]+\"?[^ \t\r\n\")]+\"?"
    "MinGW tracer declares a unique output name")
forbid_regex(tracer_cmake_code
    "OUTPUT_NAME[ \t\r\n]+\"?(AnomalyR5|xrEngine|xray_r5_linux_tracer)\"?([^A-Za-z0-9_]|$)"
    "output-name collision with an existing R5 executable")

set(forbidden_target_dependency
    "(^|[^A-Za-z0-9_])(xrRender_R4|xrRenderPC_R4|xrRenderPC_R5|xrCore|xrSound|xrEngine|xrGame|xray_r5_linux_tracer|xray_import_d3d(9|10|11|12|compiler)|xray_import_dxgi|xray_import_dxguid|d3d(9|10|11|12)|d3dcompiler(_[0-9]+)?|d3dx(9|10|11)|dxgi|dxguid|dxsdk|nvapi(64)?|nvml|(lib)?nvcuda(\.a)?|nvidia[A-Za-z0-9_.+-]*)([^A-Za-z0-9_]|$)")
forbid_regex(tracer_cmake_code "${forbidden_target_dependency}" "forbidden direct or textual tracer target dependency")
forbid_regex(tracer_cmake_code
    "add_dependencies\\([ \t\r\n]*xray_r5_mingw_tracer[^)]*(xrRender_R4|xrRenderPC_R4|xrRenderPC_R5|xrCore|xrSound|xrEngine|xrGame|xray_r5_linux_tracer)"
    "forbidden explicit tracer build dependency")

# xrEngine deliberately uses add_executable(... WIN32 ...), but the tracer's
# stderr markers require a console subsystem and must not copy that convention.
forbid_regex(tracer_cmake_code
    "add_executable\\([ \t\r\n]*xray_r5_mingw_tracer[ \t\r\n]+WIN32([^A-Za-z0-9_]|$)|WIN32_EXECUTABLE[ \t\r\n]+(ON|TRUE|1)|-mwindows|subsystem[,=:]windows"
    "GUI subsystem that hides deterministic console markers")

set(forbidden_tracer_include
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*(xrRenderPC_R4|xrEngine|xrGame|RenderFactory|d3d(9|10|11|12|compiler)|dxgi|d3dx|dxsdk|nvapi|nvml)[^>\"\n]*[>\"]")
forbid_regex(tracer_source_code "${forbidden_tracer_include}"
    "R4, DirectX, engine/game, RenderFactory, or NVIDIA header include")
forbid_regex(tracer_source_code
    "(^|[^A-Za-z0-9_])(R4RenderDeviceRender|xrRender_R4|xrRenderPC_R4|ID3D[A-Za-z0-9_]*|D3D(9|10|11|12)_[A-Za-z0-9_]*|DXGI_[A-Za-z0-9_]*|D3DX[A-Za-z0-9_]*|RenderFactory|RImplementation|g_pGame(Level|Persistent)|psDeviceFlags|GEnv)([^A-Za-z0-9_]|$)"
    "R4, DirectX, RenderFactory, or renderer-global symbol")
forbid_regex(tracer_source_code
    "(^|[^A-Za-z0-9_:])(Device|Render|HW)[ \t]*(\\.|->)"
    "legacy renderer-global access")
forbid_regex(tracer_source_code
    "(^|\n)[ \t]*#[ \t]*include[ \t]*[<\"][^>\"\n]*(xrEngine|xrGame)[/\\\\][^>\"\n]*[>\"]"
    "xrEngine or xrGame source include")

require_regex(tracer_source_code
    "(^|[^A-Za-z0-9_])create_sdl_platform_runtime[ \t\r\n]*\\("
    "SDL platform runtime creation")
require_regex(tracer_source_code
    "(^|[^A-Za-z0-9_])create_sdl_r5_vulkan_surface_provider[ \t\r\n]*\\("
    "SDL R5 Vulkan surface provider creation")
require_regex(tracer_source_code
    "(^|[^A-Za-z0-9_])VulkanCore[ \t\r\n]+core[ \t\r\n]*\\("
    "direct scoped R5 VulkanCore use")
foreach(method IN ITEMS initialize begin_frame end_frame shutdown)
    require_regex(tracer_source_code
        "core\\.${method}[ \t\r\n]*\\("
        "R5 VulkanCore ${method} lifecycle call")
endforeach()
require_regex(tracer_source_code
    "WindowGraphicsCapability::Vulkan"
    "Vulkan-capable SDL window")
require_regex(tracer_source_code
    "window_state[ \t\r\n]*\\([ \t\r\n]*\\)[ \t\r\n]*\\.observed"
    "observed platform window-state access")
require_regex(tracer_source_code
    "FrameWindowState[ \t\r\n]+[A-Za-z0-9_]+[ \t\r\n]*=[ \t\r\n]*frame_window_state[ \t\r\n]*\\("
    "per-iteration conversion to FrameWindowState")
require_ordered_literals(tracer_source_code
    "frame count advances after end_frame unless no frame was completed"
    "status = core.end_frame();"
    "status == Status::Skipped"
    "++completed_frames")
foreach(pattern IN ITEMS
    "R5RenderDeviceRender"
    "win32_native_window_handle"
    "R5RenderDeviceRender\\.h"
    "xrCore/_types\\.h"
    "windows\\.h"
    "(^|[^A-Za-z0-9_])HWND([^A-Za-z0-9_]|$)")
    forbid_regex(tracer_source_code "${pattern}"
        "Win32/xrCore R5 adapter prerequisite")
endforeach()
forbid_regex(tracer_cmake_code
    "(^|[^A-Za-z0-9_])xrRenderPC_R5([^A-Za-z0-9_]|$)"
    "engine-facing xrRenderPC_R5 adapter linkage")
forbid_regex(tracer_source_code
    "(^|[^A-Za-z0-9_])(Sound|build_id|build_date|is_console_mark|get_modded_exes_[A-Za-z0-9_]*|printLuaStack|Console|Lua|Debug|Memory)([^A-Za-z0-9_]|$)"
    "fake engine or bootstrap compatibility symbol")

require_regex(tracer_source_code "\"--frames\"" "--frames command-line option")
require_regex(tracer_source_code
    "(--frames[^\n]*(argc|argv)|(argc|argv)[^\n]*--frames)"
    "--frames argument parsing")
require_regex(tracer_source_code
    "(from_chars|strtou(ll|l)|stou(ll|l)|sscanf)[ \t\r\n]*\\("
    "numeric --frames conversion")
require_regex(tracer_source_code
    "(Max|MAX|maximum|max_)[A-Za-z0-9_]*[Ff]rames|[Ff]rame[A-Za-z0-9_]*(Max|MAX|Limit|LIMIT)|[A-Za-z0-9_]*[Ff]rames[A-Za-z0-9_]*[ \t\r\n]*[<>]=?[ \t\r\n]*[A-Za-z0-9_]+"
    "explicit --frames upper bound")
require_regex(tracer_source_code
    "[A-Za-z0-9_]*[Ff]rames[A-Za-z0-9_]*[ \t\r\n]*(==|<=)[ \t\r\n]*0|0[ \t\r\n]*(==|>=)[ \t\r\n]*[A-Za-z0-9_]*[Ff]rames[A-Za-z0-9_]*"
    "zero-frame rejection")

foreach(marker IN ITEMS READY FRAME CLEAN_SHUTDOWN FATAL)
    require_regex(tracer_source_code
        "XRAY_R5_(MINGW_)?TRACER_${marker}([^A-Za-z0-9_]|$)"
        "deterministic ${marker} marker")
endforeach()
require_regex(tracer_source_code
    "XRAY_R5_(MINGW_)?TRACER_FRAME[^\n]*(frame|index|number|count)="
    "frame marker carries a deterministic frame identifier")

# Keep native Linux target selection and its independent source contract intact.
require_regex(native_tracer_cmake
    "add_executable\\([ \t\r\n]*xray_r5_linux_tracer([ \t\r\n]|\\))"
    "separate native Linux tracer target remains declared")
forbid_regex(native_tracer_cmake
    "xray_r5_mingw_tracer|xrR5MinGWTracer"
    "MinGW tracer identity in the native tracer target")
require_regex(root_cmake
    "add_subdirectory\\(tests/native_r5_contract\\)"
    "native R5 contract remains registered")
require_regex(root_cmake
    "if\\(WIN32[ \t\r\n]+AND[ \t\r\n]+MINGW[ \t\r\n]+AND[ \t\r\n]+XRAY_BUILD_MINGW[ \t\r\n]+AND[ \t\r\n]+NOT[ \t\r\n]+XRAY_BUILD_NATIVE_LINUX[ \t\r\n]+AND[ \t\r\n]+XRAY_BUILD_VARIANT[ \t\r\n]+STREQUAL[ \t\r\n]+\"r5-vulkan\"[ \t\r\n]+AND[ \t\r\n]+XRAY_PLATFORM_FAMILY[ \t\r\n]+STREQUAL[ \t\r\n]+\"windows-vulkan\"\\)[ \t\r\n]*add_subdirectory\\(tests/mingw_r5_contract\\)"
    "MinGW R5 contract remains separately registered")
require_regex(native_contract_cmake
    "NAME[ \t\r\n]+xray\\.native_r5_source_contract"
    "native source contract test remains independently registered")
require_regex(layers_cmake
    "if\\(XRAY_BUILD_VARIANT[ \t\r\n]+STREQUAL[ \t\r\n]+\"r5-vulkan\"\\)[ \t\r\n]*add_subdirectory\\(xrRenderPC_R5\\)[ \t\r\n]*elseif\\(XRAY_BUILD_WINDOWS_DX11\\)[ \t\r\n]*add_subdirectory\\(xrRenderPC_R4\\)"
    "R5 and preserved R4 renderer branches remain separate")

message(STATUS "MinGW R5 source contract passed")
