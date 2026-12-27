# Configure-time checks inspect the MinGW tracer target CMake actually created.
# Source-level checks below keep the textual platform and dependency boundary
# explicit without introducing a general dependency-analysis framework.
if(NOT XRAY_BUILD_MINGW OR NOT MINGW)
    message(FATAL_ERROR "The MinGW R5 contract must run with a MinGW toolchain")
endif()
if(XRAY_BUILD_NATIVE_LINUX OR NOT WIN32)
    message(FATAL_ERROR "The MinGW R5 contract must configure a Windows target, not native Linux")
endif()
if(NOT XRAY_BUILD_VARIANT STREQUAL "r5-vulkan")
    message(FATAL_ERROR "The MinGW R5 contract requires XRAY_BUILD_VARIANT=r5-vulkan")
endif()
if(NOT XRAY_PLATFORM_FAMILY STREQUAL "windows-vulkan")
    message(FATAL_ERROR "MinGW R5 must use the windows-vulkan platform family; got: ${XRAY_PLATFORM_FAMILY}")
endif()

foreach(required_target IN ITEMS
    xrRenderPC_R5Core
    xrSdlPlatformRuntime
    xrPlatformRuntime
    xray_r5_mingw_tracer
    xray_vulkan_headers
    xray_volk
)
    if(NOT TARGET ${required_target})
        message(FATAL_ERROR "MinGW R5 target is missing: ${required_target}")
    endif()
endforeach()
if(NOT DEFINED XRAY_SDL3_TARGET OR NOT TARGET ${XRAY_SDL3_TARGET})
    message(FATAL_ERROR "MinGW R5 SDL3 target is missing: ${XRAY_SDL3_TARGET}")
endif()

get_target_property(tracer_type xray_r5_mingw_tracer TYPE)
if(NOT tracer_type STREQUAL "EXECUTABLE")
    message(FATAL_ERROR "xray_r5_mingw_tracer must be an executable; got: ${tracer_type}")
endif()

get_target_property(tracer_source_dir xray_r5_mingw_tracer SOURCE_DIR)
get_target_property(tracer_sources xray_r5_mingw_tracer SOURCES)
set(normalized_sources)
foreach(source IN LISTS tracer_sources)
    if(source MATCHES "\\$<")
        message(FATAL_ERROR "MinGW R5 tracer source set must be unconditional: ${source}")
    endif()
    get_filename_component(source_absolute "${source}" ABSOLUTE BASE_DIR "${tracer_source_dir}")
    file(RELATIVE_PATH normalized_source "${tracer_source_dir}" "${source_absolute}")
    string(REPLACE "\\" "/" normalized_source "${normalized_source}")
    list(APPEND normalized_sources "${normalized_source}")
endforeach()
list(SORT normalized_sources)
if(NOT "${normalized_sources}" STREQUAL "main.cpp")
    message(FATAL_ERROR
        "MinGW R5 tracer production source set changed. Expected: main.cpp; actual: ${normalized_sources}")
endif()

function(assert_exact_target_sources target expected_sources)
    get_target_property(source_dir "${target}" SOURCE_DIR)
    set(sources)
    foreach(source_property IN ITEMS SOURCES INTERFACE_SOURCES)
        get_target_property(property_sources "${target}" ${source_property})
        if(property_sources AND NOT property_sources MATCHES "-NOTFOUND$")
            list(APPEND sources ${property_sources})
        endif()
    endforeach()
    list(REMOVE_DUPLICATES sources)
    set(normalized_sources)
    foreach(source IN LISTS sources)
        if(source MATCHES "\\$<")
            message(FATAL_ERROR "MinGW R5 target source set must be unconditional on ${target}: ${source}")
        endif()
        get_filename_component(source_absolute "${source}" ABSOLUTE BASE_DIR "${source_dir}")
        file(RELATIVE_PATH normalized_source "${source_dir}" "${source_absolute}")
        string(REPLACE "\\" "/" normalized_source "${normalized_source}")
        list(APPEND normalized_sources "${normalized_source}")
    endforeach()
    list(SORT normalized_sources)
    set(sorted_expected_sources ${expected_sources})
    list(SORT sorted_expected_sources)
    if(NOT "${normalized_sources}" STREQUAL "${sorted_expected_sources}")
        message(FATAL_ERROR
            "MinGW R5 production source set changed on ${target}. "
            "Expected: ${sorted_expected_sources}; actual: ${normalized_sources}")
    endif()
endfunction()

assert_exact_target_sources(xrRenderPC_R5Core
    "R5CanonicalGeometryArena.cpp;R5CanonicalGeometryArena.h;R5DdsImage.cpp;R5DdsImage.h;R5DrawPacket.h;R5FrameEnvironment.cpp;R5FrameEnvironment.h;R5GameplayScene.cpp;R5GameplayScene.h;R5OrderedDraws.h;R5PipelineCacheFile.cpp;R5PipelineCacheFile.h;R5Wallmarks.h;R5FrameRecipe.cpp;R5FrameRecipe.h;R5FrameResources.cpp;R5FrameResources.h;R5LightWorld.cpp;R5LightWorld.h;R5RenderGraph.cpp;R5RenderGraph.h;R5RenderGraphExecution.cpp;R5RenderGraphExecution.h;R5RenderGraphLayout.cpp;R5RenderGraphLayout.h;R5RenderGraphRendering.cpp;R5RenderGraphRendering.h;R5RenderGraphResources.cpp;R5RenderGraphResources.h;R5RenderGraphRuntime.cpp;R5RenderGraphRuntime.h;R5RenderGraphShaderCompiler.cpp;R5RenderGraphShaderCompiler.h;R5RenderGraphShaderContract.cpp;R5RenderGraphShaderContract.h;R5RenderGraphSynchronization.cpp;R5RenderGraphSynchronization.h;R5RenderGraphVulkanLayout.cpp;R5RenderGraphVulkanLayout.h;R5SampledImageStreaming.cpp;R5SampledImageStreaming.h;R5SpotShadowAtlas.cpp;R5SpotShadowAtlas.h;R5SunCascades.cpp;R5SunCascades.h;R5SurfaceContract.cpp;R5SurfaceContract.h;R5VulkanCore.cpp;R5VulkanCore.h;R5VulkanMemory.cpp;R5VulkanMemory.h;Shaders/canonical_deffer_base_flat.frag.hlsl;Shaders/canonical_deffer_base_flat.frag.spv;Shaders/canonical_deffer_base_flat.frag.spv.inc;Shaders/canonical_deffer_base_flat.provenance.json;Shaders/canonical_deffer_base_flat.vert.hlsl;Shaders/canonical_deffer_base_flat.vert.spv;Shaders/canonical_deffer_base_flat.vert.spv.inc;Shaders/canonical_deffer_base_lmh_flat.frag.hlsl;Shaders/canonical_deffer_base_lmh_flat.frag.spv;Shaders/canonical_deffer_base_lmh_flat.frag.spv.inc;Shaders/canonical_deffer_base_lmh_flat.provenance.json;Shaders/canonical_deffer_base_lmh_flat.vert.hlsl;Shaders/canonical_deffer_base_lmh_flat.vert.spv;Shaders/canonical_deffer_base_lmh_flat.vert.spv.inc;Shaders/bootstrap_noncanonical_sampled_opaque.frag;Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv;Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv.inc;Shaders/bootstrap_noncanonical_sampled_opaque.provenance.json;Shaders/bootstrap_noncanonical_sampled_opaque.vert;Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv;Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv.inc;Shaders/bootstrap_position_color.frag;Shaders/bootstrap_position_color.frag.spv;Shaders/bootstrap_position_color.frag.spv.inc;Shaders/bootstrap_position_color.provenance.json;Shaders/bootstrap_position_color.vert;Shaders/bootstrap_position_color.vert.spv;Shaders/bootstrap_position_color.vert.spv.inc;Shaders/bootstrap_ui.frag;Shaders/bootstrap_ui.frag.spv;Shaders/bootstrap_ui.frag.spv.inc;Shaders/bootstrap_ui.provenance.json;Shaders/bootstrap_ui.vert;Shaders/bootstrap_ui.vert.spv;Shaders/bootstrap_ui.vert.spv.inc")
assert_exact_target_sources(xrSdlPlatformRuntime
    "../xrEngine/Platform/SdlCursorPolicy.h;../xrEngine/Platform/SdlKeyboardTranslation.cpp;../xrEngine/Platform/SdlKeyboardTranslation.h;../xrEngine/Platform/SdlMouseTranslation.h;../xrEngine/Platform/SdlPlatformRuntime.cpp;../xrEngine/Platform/SdlPlatformRuntime.h;../xrEngine/Platform/SdlVulkanBridge.h")
assert_exact_target_sources(xrPlatformRuntime
    "PlatformRuntime.cpp;PlatformRuntime.h;PlatformRuntimeBackend.h")
assert_exact_target_sources(xrInputContract "InputCodes.h;InputEvent.h")

get_target_property(tracer_links xray_r5_mingw_tracer LINK_LIBRARIES)
set(expected_tracer_links xray_build_settings xrRenderPC_R5Core xrSdlPlatformRuntime)
if(NOT "${tracer_links}" STREQUAL "${expected_tracer_links}")
    message(FATAL_ERROR
        "MinGW R5 tracer direct target links changed. "
        "Expected: ${expected_tracer_links}; actual: ${tracer_links}")
endif()

if(NOT XRAY_BUILD_WINDOWS_DX11 OR NOT XRAY_STAGE_RUNTIME_DLLS)
    message(FATAL_ERROR "MinGW R5 tracer runtime DLL staging must remain enabled")
endif()
if(NOT XRAY_SDL3_DLL OR NOT EXISTS "${XRAY_SDL3_DLL}")
    message(FATAL_ERROR "MinGW R5 tracer requires a stageable SDL3 runtime DLL: ${XRAY_SDL3_DLL}")
endif()
if(NOT XRAY_MINGW_RUNTIME_DIR)
    message(FATAL_ERROR "MinGW R5 tracer requires XRAY_MINGW_RUNTIME_DIR for runtime DLL staging")
endif()
foreach(runtime_dll IN LISTS XRAY_MINGW_RUNTIME_DLLS)
    if(NOT EXISTS "${XRAY_MINGW_RUNTIME_DIR}/${runtime_dll}")
        message(FATAL_ERROR
            "MinGW R5 tracer runtime DLL is not stageable: ${XRAY_MINGW_RUNTIME_DIR}/${runtime_dll}")
    endif()
endforeach()

function(collect_target_closure_candidates root_target output)
    set(pending_targets "${root_target}")
    set(candidate_targets)

    while(pending_targets)
        list(POP_FRONT pending_targets current_target)
        if(current_target IN_LIST candidate_targets OR NOT TARGET "${current_target}")
            continue()
        endif()
        list(APPEND candidate_targets "${current_target}")

        foreach(property IN ITEMS LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
            get_target_property(values "${current_target}" ${property})
            if(NOT values OR values MATCHES "-NOTFOUND$")
                continue()
            endif()

            foreach(value IN LISTS values)
                # This configure-time pass intentionally over-approximates target
                # names. The generated test below evaluates generator expressions
                # for the active MinGW configuration before accepting or following
                # any dependency.
                string(REGEX MATCHALL "[A-Za-z_][A-Za-z0-9_.:+-]*" link_candidates "${value}")
                foreach(link_candidate IN LISTS link_candidates)
                    if(TARGET "${link_candidate}" AND NOT link_candidate IN_LIST candidate_targets)
                        list(APPEND pending_targets "${link_candidate}")
                    endif()
                endforeach()
            endforeach()
        endforeach()
    endwhile()
    set(${output} "${candidate_targets}" PARENT_SCOPE)
endfunction()

collect_target_closure_candidates(xray_r5_mingw_tracer closure_candidates)

set(closure_test_script [=[
set(forbidden_target_pattern
    "(^|[^a-z0-9_])(xrrender_r4|xrrenderpc_r4|xrrenderpc_r5|xrcore|xrsound|xrengine|xrgame|xray_r5_linux_tracer|xray_import_d3d(9|10|11|12|compiler)|xray_import_dxgi|xray_import_dxguid|d3d(9|10|11|12)|d3dcompiler(_[0-9]+)?|d3dx(9|10|11)|dxgi|dxguid|dxsdk|nvapi(64)?|nvml|(lib)?nvcuda(\.a)?|nvidia[a-z0-9_.+-]*)([^a-z0-9_]|$)")

function(check_closure_values target property values)
    foreach(value IN LISTS values)
        string(TOLOWER "${value}" lower_value)
        if((property MATCHES "LINK_LIBRARIES$" OR property STREQUAL "IMPORTED_ARTIFACT") AND
            lower_value MATCHES "(^|[/\\\\])(lib)?vulkan(-1)?([.]dll[.]a|[.]a|[.]lib|[.]dll)?$|^vulkan(-1)?$")
            message(FATAL_ERROR
                "MinGW R5 tracer closure links a system Vulkan loader through ${target} ${property}: ${value}")
        endif()
        if(property MATCHES "INCLUDE_DIRECTORIES$" AND
            lower_value MATCHES "[/\\\\](xrrenderpc_r5|xrengine[/\\\\]platform)[/\\\\]?$")
            continue()
        endif()
        string(REGEX MATCH "${forbidden_target_pattern}" forbidden_match "${lower_value}")
        if(NOT forbidden_match STREQUAL "")
            message(FATAL_ERROR
                "MinGW R5 tracer closure carries a forbidden dependency through ${target} ${property}: ${value}")
        endif()
    endforeach()
endfunction()

set(pending_targets xray_r5_mingw_tracer)
set(visited_targets)
while(pending_targets)
    list(POP_FRONT pending_targets current_target)
    if(current_target IN_LIST visited_targets)
        continue()
    endif()
    list(APPEND visited_targets "${current_target}")
    list(FIND closure_targets "${current_target}" current_index)
    if(current_index EQUAL -1)
        message(FATAL_ERROR "MinGW R5 tracer closure reached an unknown target: ${current_target}")
    endif()

    foreach(property IN ITEMS
        LINK_LIBRARIES INTERFACE_LINK_LIBRARIES
        LINK_OPTIONS INTERFACE_LINK_OPTIONS
        INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
        set(values "${closure_${property}_${current_index}}")
        check_closure_values("${current_target}" "${property}" "${values}")

        if(property STREQUAL "LINK_LIBRARIES" OR property STREQUAL "INTERFACE_LINK_LIBRARIES")
            foreach(value IN LISTS values)
                string(REGEX MATCHALL "[A-Za-z_][A-Za-z0-9_.:+-]*" link_candidates "${value}")
                foreach(link_candidate IN LISTS link_candidates)
                    if(link_candidate IN_LIST closure_targets AND NOT link_candidate IN_LIST visited_targets)
                        list(APPEND pending_targets "${link_candidate}")
                    endif()
                endforeach()
            endforeach()
        endif()
    endforeach()

    check_closure_values("${current_target}" "IMPORTED_ARTIFACT" "${closure_artifacts_${current_index}}")
endwhile()

foreach(required_closure_target IN LISTS required_closure_targets)
    if(NOT required_closure_target IN_LIST visited_targets)
        message(FATAL_ERROR "MinGW R5 tracer closure does not reach required target: ${required_closure_target}")
    endif()
endforeach()
]=])

set(closure_targets)
set(closure_test_data)
set(closure_index 0)
foreach(candidate IN LISTS closure_candidates)
    list(APPEND closure_targets "${candidate}")
    string(APPEND closure_test_data "set(closure_target_${closure_index} [==[${candidate}]==])\n")
    foreach(property IN ITEMS
        LINK_LIBRARIES INTERFACE_LINK_LIBRARIES
        LINK_OPTIONS INTERFACE_LINK_OPTIONS
        INCLUDE_DIRECTORIES INTERFACE_INCLUDE_DIRECTORIES)
        string(APPEND closure_test_data
            "set(closure_${property}_${closure_index} [==[$<TARGET_GENEX_EVAL:${candidate},$<TARGET_PROPERTY:${candidate},${property}>>]==])\n")
    endforeach()

    get_target_property(candidate_imported "${candidate}" IMPORTED)
    get_target_property(candidate_type "${candidate}" TYPE)
    if(candidate_imported AND candidate_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|UNKNOWN_LIBRARY)$")
        string(APPEND closure_test_data
            "set(closure_artifacts_${closure_index} [==[$<TARGET_FILE:${candidate}>]==])\n")
        if(candidate_type MATCHES "^(SHARED_LIBRARY|MODULE_LIBRARY)$")
            string(APPEND closure_test_data
                "list(APPEND closure_artifacts_${closure_index} [==[$<TARGET_LINKER_FILE:${candidate}>]==])\n")
        endif()
    else()
        string(APPEND closure_test_data "set(closure_artifacts_${closure_index})\n")
    endif()
    math(EXPR closure_index "${closure_index} + 1")
endforeach()

string(PREPEND closure_test_script
    "set(closure_targets [==[${closure_targets}]==])\n"
    "set(required_closure_targets [==[xrRenderPC_R5Core;xrSdlPlatformRuntime;xrPlatformRuntime;xray::vulkan_headers;xray::volk;${XRAY_SDL3_TARGET}]==])\n"
    "${closure_test_data}")

set(closure_test_path "${CMAKE_CURRENT_BINARY_DIR}/MinGWR5TargetClosure-$<CONFIG>.cmake")
file(GENERATE OUTPUT "${closure_test_path}" CONTENT "${closure_test_script}")
add_test(
    NAME xray.mingw_r5_target_closure
    COMMAND "${CMAKE_COMMAND}" -P "${closure_test_path}"
)

# xrEngine is intentionally a GUI executable, but this tracer's deterministic
# stderr markers are its observable contract, so it must retain the console
# subsystem rather than copying xrEngine's WIN32 target shape.
get_target_property(tracer_win32 xray_r5_mingw_tracer WIN32_EXECUTABLE)
if(tracer_win32)
    message(FATAL_ERROR "xray_r5_mingw_tracer must retain the console subsystem for its markers")
endif()
foreach(property IN ITEMS LINK_OPTIONS INTERFACE_LINK_OPTIONS)
    get_target_property(values xray_r5_mingw_tracer ${property})
    foreach(value IN LISTS values)
        string(TOLOWER "${value}" lower_value)
        if(lower_value MATCHES "(^|[,=:])-?mwindows($|[,=:])" OR
            lower_value MATCHES "subsystem[,=:]windows")
            message(FATAL_ERROR "MinGW R5 tracer hides console markers through a GUI link option: ${value}")
        endif()
    endforeach()
endforeach()

get_target_property(tracer_output_name xray_r5_mingw_tracer OUTPUT_NAME)
if(NOT tracer_output_name OR tracer_output_name STREQUAL "tracer_output_name-NOTFOUND")
    message(FATAL_ERROR "xray_r5_mingw_tracer must declare an explicit unique OUTPUT_NAME")
endif()
if(tracer_output_name STREQUAL "AnomalyR5" OR
    tracer_output_name STREQUAL "xrEngine" OR
    tracer_output_name STREQUAL "xray_r5_linux_tracer")
    message(FATAL_ERROR "MinGW R5 tracer output name collides with an existing R5 executable: ${tracer_output_name}")
endif()
foreach(other_target IN ITEMS xrEngine xray_r5_linux_tracer)
    if(TARGET ${other_target})
        get_target_property(other_output_name ${other_target} OUTPUT_NAME)
        if(NOT other_output_name OR other_output_name MATCHES "-NOTFOUND$")
            set(other_output_name "${other_target}")
        endif()
        if(tracer_output_name STREQUAL other_output_name)
            message(FATAL_ERROR
                "MinGW R5 tracer output name collides with ${other_target}: ${tracer_output_name}")
        endif()
    endif()
endforeach()

add_test(
    NAME xray.mingw_r5_source_contract
    COMMAND "${CMAKE_COMMAND}"
        "-DXRAY_REPOSITORY_ROOT=${CMAKE_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/MinGWR5SourceContract.cmake"
)
