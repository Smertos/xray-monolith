add_executable(xray_r5_vulkan_core_tests
    R5VulkanCoreTests.cpp
)

xray_apply_target_defaults(xray_r5_vulkan_core_tests)
target_link_libraries(xray_r5_vulkan_core_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_vulkan_core_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_vulkan_core COMMAND xray_r5_vulkan_core_tests)

add_executable(xray_r5_vulkan_memory_tests
    R5VulkanMemoryTests.cpp
)

xray_apply_target_defaults(xray_r5_vulkan_memory_tests)
target_link_libraries(xray_r5_vulkan_memory_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_vulkan_memory_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_vulkan_memory COMMAND xray_r5_vulkan_memory_tests)

add_executable(xray_r5_sampled_image_streaming_tests
    R5SampledImageStreamingTests.cpp
)

xray_apply_target_defaults(xray_r5_sampled_image_streaming_tests)
target_link_libraries(xray_r5_sampled_image_streaming_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_sampled_image_streaming_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_sampled_image_streaming
    COMMAND xray_r5_sampled_image_streaming_tests)

add_executable(xray_r5_canonical_geometry_arena_tests
    R5CanonicalGeometryArenaTests.cpp
)

xray_apply_target_defaults(xray_r5_canonical_geometry_arena_tests)
target_link_libraries(xray_r5_canonical_geometry_arena_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_canonical_geometry_arena_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_canonical_geometry_arena
    COMMAND xray_r5_canonical_geometry_arena_tests)

add_executable(xray_r5_frame_recipe_tests
    R5FrameRecipeTests.cpp
)

xray_apply_target_defaults(xray_r5_frame_recipe_tests)
target_link_libraries(xray_r5_frame_recipe_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_frame_recipe_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_frame_recipe COMMAND xray_r5_frame_recipe_tests)

add_executable(xray_r5_render_graph_tests
    R5RenderGraphTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_tests)
target_link_libraries(xray_r5_render_graph_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph COMMAND xray_r5_render_graph_tests)

add_executable(xray_r5_render_graph_shader_contract_tests
    R5RenderGraphShaderContractTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_shader_contract_tests)
target_link_libraries(xray_r5_render_graph_shader_contract_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_shader_contract_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_shader_contract
    COMMAND xray_r5_render_graph_shader_contract_tests)

add_executable(xray_r5_render_graph_shader_compiler_tests
    R5RenderGraphShaderCompilerTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_shader_compiler_tests)
target_link_libraries(xray_r5_render_graph_shader_compiler_tests PRIVATE xrRenderPC_R5ShaderRuntime xrRenderPC_R5Core)
target_compile_definitions(xray_r5_render_graph_shader_compiler_tests PRIVATE
    XRAY_R5_TEST_GAME_SHADERS="${CMAKE_SOURCE_DIR}/gamedata/shaders"
)
xray_stage_dxc_runtime(xray_r5_render_graph_shader_compiler_tests)

set_target_properties(xray_r5_render_graph_shader_compiler_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_shader_compiler
    COMMAND xray_r5_render_graph_shader_compiler_tests)

add_executable(xray_r5_gameplay_abi_tests
    R5GameplayAbiTests.cpp
)

xray_apply_target_defaults(xray_r5_gameplay_abi_tests)
target_link_libraries(xray_r5_gameplay_abi_tests PRIVATE xrRenderPC_R5Core)
target_compile_definitions(xray_r5_gameplay_abi_tests PRIVATE
    XRAY_R5_TEST_GAME_SHADERS="${CMAKE_SOURCE_DIR}/gamedata/shaders"
)
xray_stage_dxc_runtime(xray_r5_gameplay_abi_tests)

set_target_properties(xray_r5_gameplay_abi_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_gameplay_abi COMMAND xray_r5_gameplay_abi_tests)

add_executable(xray_r5_gameplay_scene_tests
    R5GameplaySceneTests.cpp
)

xray_apply_target_defaults(xray_r5_gameplay_scene_tests)
target_link_libraries(xray_r5_gameplay_scene_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_gameplay_scene_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_gameplay_scene COMMAND xray_r5_gameplay_scene_tests)

add_executable(xray_r5_wallmarks_tests
    R5WallmarksTests.cpp
)

xray_apply_target_defaults(xray_r5_wallmarks_tests)
target_link_libraries(xray_r5_wallmarks_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_wallmarks_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_wallmarks COMMAND xray_r5_wallmarks_tests)

add_executable(xray_r5_render_graph_layout_tests
    R5RenderGraphLayoutTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_layout_tests)
target_link_libraries(xray_r5_render_graph_layout_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_layout_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_layout COMMAND xray_r5_render_graph_layout_tests)

add_executable(xray_r5_render_graph_rendering_tests
    R5RenderGraphRenderingTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_rendering_tests)
target_link_libraries(xray_r5_render_graph_rendering_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_rendering_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_rendering
    COMMAND xray_r5_render_graph_rendering_tests)

add_executable(xray_r5_render_graph_execution_tests
    R5RenderGraphExecutionTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_execution_tests)
target_link_libraries(xray_r5_render_graph_execution_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_execution_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_execution
    COMMAND xray_r5_render_graph_execution_tests)

add_executable(xray_r5_render_graph_synchronization_tests
    R5RenderGraphSynchronizationTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_synchronization_tests)
target_link_libraries(xray_r5_render_graph_synchronization_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_synchronization_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_synchronization
    COMMAND xray_r5_render_graph_synchronization_tests)

add_executable(xray_r5_render_graph_vulkan_layout_tests
    R5RenderGraphVulkanLayoutTests.cpp
)

xray_apply_target_defaults(xray_r5_render_graph_vulkan_layout_tests)
target_link_libraries(xray_r5_render_graph_vulkan_layout_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_render_graph_vulkan_layout_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_render_graph_vulkan_layout
    COMMAND xray_r5_render_graph_vulkan_layout_tests)

add_executable(xray_r5_surface_contract_tests
    R5SurfaceContractTests.cpp
)

xray_apply_target_defaults(xray_r5_surface_contract_tests)
target_link_libraries(xray_r5_surface_contract_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_surface_contract_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_surface_contract COMMAND xray_r5_surface_contract_tests)

add_executable(xray_r5_light_world_tests
    R5LightWorldTests.cpp
)

xray_apply_target_defaults(xray_r5_light_world_tests)
target_link_libraries(xray_r5_light_world_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_light_world_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_light_world COMMAND xray_r5_light_world_tests)

add_executable(xray_r5_spot_shadow_atlas_tests
    R5SpotShadowAtlasTests.cpp
)

xray_apply_target_defaults(xray_r5_spot_shadow_atlas_tests)
target_link_libraries(xray_r5_spot_shadow_atlas_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_spot_shadow_atlas_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_spot_shadow_atlas COMMAND xray_r5_spot_shadow_atlas_tests)

add_executable(xray_r5_sun_cascades_tests
    R5SunCascadesTests.cpp
)

xray_apply_target_defaults(xray_r5_sun_cascades_tests)
target_link_libraries(xray_r5_sun_cascades_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_sun_cascades_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_sun_cascades COMMAND xray_r5_sun_cascades_tests)

add_executable(xray_r5_vulkan_device_tests
    R5VulkanDeviceTests.cpp
)

xray_apply_target_defaults(xray_r5_vulkan_device_tests)
target_link_libraries(xray_r5_vulkan_device_tests PRIVATE
    xrRenderPC_R5Core
    xrRenderPC_R5ShaderRuntime
    ${CMAKE_DL_LIBS}
)
target_compile_definitions(xray_r5_vulkan_device_tests PRIVATE
    XRAY_R5_TEST_GAME_SHADERS="${CMAKE_SOURCE_DIR}/gamedata/shaders"
)
xray_stage_dxc_runtime(xray_r5_vulkan_device_tests)

set_target_properties(xray_r5_vulkan_device_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_vulkan_device COMMAND xray_r5_vulkan_device_tests)
# Exit code 77: no Vulkan device, for example on a build machine without a driver.
# The settings file adds synchronization validation to the validation layer.
set_tests_properties(xray.r5_vulkan_device PROPERTIES SKIP_RETURN_CODE 77
    ENVIRONMENT "VK_LAYER_SETTINGS_PATH=${CMAKE_CURRENT_SOURCE_DIR}/vk_layer_settings.txt")

add_executable(xray_r5_model_pool_tests
    R5ModelPoolTests.cpp
)

xray_apply_target_defaults(xray_r5_model_pool_tests)
target_link_libraries(xray_r5_model_pool_tests PRIVATE xrRenderPC_R5Core)

set_target_properties(xray_r5_model_pool_tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)

add_test(NAME xray.r5_model_pool COMMAND xray_r5_model_pool_tests)
