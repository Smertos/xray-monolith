xray_add_test_group(xray_r5_core_tests TESTS
    xray.r5_benchmark_plan R5BenchmarkPlanTests.cpp
    xray.r5_canonical_geometry_arena R5CanonicalGeometryArenaTests.cpp
    xray.r5_frame_capture R5FrameCaptureTests.cpp
    xray.r5_frame_recipe R5FrameRecipeTests.cpp
    xray.r5_gameplay_abi R5GameplayAbiTests.cpp
    xray.r5_gameplay_scene R5GameplaySceneTests.cpp
    xray.r5_geometry_optimization R5GeometryOptimizationTests.cpp
    xray.r5_input_pacer R5InputPacerTests.cpp
    xray.r5_model_pool R5ModelPoolTests.cpp
    xray.r5_render_graph R5RenderGraphTests.cpp
    xray.r5_render_graph_execution R5RenderGraphExecutionTests.cpp
    xray.r5_render_graph_layout R5RenderGraphLayoutTests.cpp
    xray.r5_render_graph_rendering R5RenderGraphRenderingTests.cpp
    xray.r5_render_graph_shader_compiler R5RenderGraphShaderCompilerTests.cpp
    xray.r5_render_graph_shader_contract R5RenderGraphShaderContractTests.cpp
    xray.r5_render_graph_synchronization R5RenderGraphSynchronizationTests.cpp
    xray.r5_render_graph_vulkan_layout R5RenderGraphVulkanLayoutTests.cpp
    xray.r5_sampled_image_streaming R5SampledImageStreamingTests.cpp
    xray.r5_shorter_indices R5ShorterIndicesTests.cpp
    xray.r5_sun_cascades R5SunCascadesTests.cpp
    xray.r5_surface_contract R5SurfaceContractTests.cpp
    xray.r5_texture_retention R5TextureRetentionTests.cpp
    xray.r5_frame_task R5FrameTaskTests.cpp
    xray.r5_triangle_copies R5TriangleCopiesTests.cpp
    xray.r5_vulkan_core R5VulkanCoreTests.cpp
    xray.r5_vulkan_device R5VulkanDeviceTests.cpp
    xray.r5_vulkan_memory R5VulkanMemoryTests.cpp
    xray.r5_wallmarks R5WallmarksTests.cpp
    xray.r5_world_queue R5WorldQueueTests.cpp
    # These undefine NDEBUG, so they come last in a unity file.
    xray.r5_light_world R5LightWorldTests.cpp
    xray.r5_occlusion R5OcclusionTests.cpp
    xray.r5_rain_maps R5RainMapsTests.cpp
    xray.r5_spot_shadow_atlas R5SpotShadowAtlasTests.cpp
)

xray_apply_target_defaults(xray_r5_core_tests)
target_link_libraries(xray_r5_core_tests PRIVATE
    xrRenderPC_R5ShaderRuntime
    xrRenderPC_R5Core
    ${CMAKE_DL_LIBS}
)
target_compile_definitions(xray_r5_core_tests PRIVATE
    XRAY_R5_TEST_GAME_SHADERS="${CMAKE_SOURCE_DIR}/gamedata/shaders"
)
xray_stage_dxc_runtime(xray_r5_core_tests)

# Each process of the device test runs a third of it.
# Exit code 77: no Vulkan device, for example on a build machine without a driver.
# The settings file adds synchronization validation to the validation layer.
foreach(_part RANGE 1 3)
    set(_test xray.r5_vulkan_device)
    if(_part GREATER 1)
        string(APPEND _test _${_part})
        add_test(NAME ${_test} COMMAND xray_r5_core_tests R5VulkanDeviceTests
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    set_property(TEST ${_test} PROPERTY SKIP_RETURN_CODE 77)
    set_property(TEST ${_test} PROPERTY ENVIRONMENT
        "VK_LAYER_SETTINGS_PATH=${CMAKE_CURRENT_SOURCE_DIR}/vk_layer_settings.txt"
        "R5_TEST_PART=${_part}/3")
endforeach()
