include(XRayVulkan)
xray_configure_vulkan()

add_library(xrRenderPC_R5ShaderRuntime STATIC
    R5LightingShaderCorpus.cpp
    R5LightingShaderCorpus.h
    R5ProgramLayout.cpp
    R5ProgramLayout.h
    R5ShaderCache.cpp
    R5ShaderCache.h
    R5ShaderCacheDirectory.cpp
    R5ShaderCacheDirectory.h
    R5ShaderProgram.cpp
    R5ShaderProgram.h
    R5ShaderProgramProvider.h
    R5ShaderSourceProvider.cpp
    R5ShaderSourceProvider.h
    R5SpirvMetadata.cpp
    R5SpirvMetadata.h
)

xray_apply_target_defaults(xrRenderPC_R5ShaderRuntime)
target_include_directories(xrRenderPC_R5ShaderRuntime
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)
target_link_libraries(xrRenderPC_R5ShaderRuntime PUBLIC xrShaderCompiler)

add_library(xrRenderPC_R5Core STATIC
    R5BenchmarkPlan.cpp
    R5BenchmarkPlan.h
    R5CanonicalGeometryArena.cpp
    R5CaptureReadback.cpp
    R5CaptureReadback.h
    R5FrameCapture.cpp
    R5FrameCapture.h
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
    R5SystemMemory.cpp
    R5SavePicture.cpp
    R5SavePicture.h
    R5SampledImageStreaming.h
    R5RenderGraphShaderCompiler.cpp
    R5RenderGraphShaderCompiler.h
    R5RenderGraphShaderContract.cpp
    R5RenderGraphShaderContract.h
    R5FrameEnvironment.cpp
    R5FrameEnvironment.h
    R5FrameResources.cpp
    R5FrameResources.h
    R5SurfaceContract.cpp
    R5SurfaceContract.h
    R5LightWorld.cpp
    R5LightWorld.h
    R5InputPacer.h
    R5Occlusion.cpp
    R5Occlusion.h
    R5RainMaps.cpp
    R5RainMaps.h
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
    Shaders/bootstrap_position_color.frag
    Shaders/bootstrap_position_color.frag.spv
    Shaders/bootstrap_position_color.frag.spv.inc
    Shaders/bootstrap_position_color.provenance.json
    Shaders/bootstrap_position_color.vert
    Shaders/bootstrap_position_color.vert.spv
    Shaders/bootstrap_position_color.vert.spv.inc
    Shaders/bootstrap_noncanonical_sampled_opaque.frag
    Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv
    Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv.inc
    Shaders/bootstrap_noncanonical_sampled_opaque.provenance.json
    Shaders/bootstrap_noncanonical_sampled_opaque.vert
    Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv
    Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv.inc
    Shaders/bootstrap_ui.frag
    Shaders/bootstrap_ui.frag.spv
    Shaders/bootstrap_ui.frag.spv.inc
    Shaders/bootstrap_ui.provenance.json
    Shaders/bootstrap_ui.vert
    Shaders/bootstrap_ui.vert.spv
    Shaders/bootstrap_ui.vert.spv.inc
)
set_source_files_properties(R5SystemMemory.cpp PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)

xray_apply_target_defaults(xrRenderPC_R5Core)

target_include_directories(xrRenderPC_R5Core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(xrRenderPC_R5Core
    PUBLIC
        xray::vulkan_headers
    PRIVATE
        xrProfiler
        xrRenderPC_R5ShaderRuntime
        xray::volk
        xray::vulkan_memory_allocator
)
target_compile_definitions(xrRenderPC_R5Core PRIVATE XRAY_R5_V1)

# Runs in each build, and compiles one small file when the commit changed.
set(_commit_source "${CMAKE_CURRENT_BINARY_DIR}/source_commit.cpp")
add_custom_target(xray_write_source_commit
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DOUTPUT=${_commit_source}"
        -P "${CMAKE_SOURCE_DIR}/cmake/scripts/write_commit.cmake"
    BYPRODUCTS "${_commit_source}"
    VERBATIM
)
add_library(xray_source_commit STATIC "${_commit_source}")
xray_apply_target_defaults(xray_source_commit)
add_dependencies(xray_source_commit xray_write_source_commit)

add_library(xrRenderPC_R5 STATIC
        R5ApplicationRender.cpp
        R5ApplicationRender.h
        R5Benchmark.cpp
        R5Benchmark.h
        R5CaptureWriter.cpp
        R5CaptureWriter.h
        R5ControlledRenderable.cpp
        R5ControlledRenderable.h
        R5EnvironmentAdapters.cpp
        R5LightAdapters.cpp
        R5LightAdapters.h
        R5ModelPool.h
        R5TextureRetention.h
        R5FrameTask.h
        R5TriangleCopies.h
        R5ObjectSpecific.cpp
        R5ObjectSpecific.h
        R5MaterialRecipes.cpp
        R5MaterialRecipes.h
        R5ParticleDefinitions.cpp
        R5ParticleDefinitions.h
        R5Particles.cpp
        R5Particles.h
        R5FontRender.cpp
        R5FontRender.h
        R5RenderDeviceRender.cpp
        R5RenderDeviceRender.h
        R5RenderFactory.cpp
        R5RenderFactory.h
        R5Portals.cpp
        R5Portals.h
        R5RenderInterface.cpp
        R5RenderInterface.h
        R5RenderGraphVfs.cpp
        R5RenderGraphVfs.h
        R5RendererGlobals.cpp
        R5RenderVisual.cpp
        R5RenderVisual.h
        R5SkeletalVisual.cpp
        R5SkeletalVisual.h
        R5SkyEffects.h
        R5RenderTarget.cpp
        R5RenderTarget.h
        R5ShaderRuntime.cpp
        R5ShaderRuntime.h
        R5StatsRender.cpp
        R5StatsRender.h
        R5UIRender.cpp
        R5UIRender.h
        R5UIShader.cpp
        R5UIShader.h
        R5UIState.h
        R5WallmarkProjector.cpp
        R5WallmarkProjector.h
        ../xrRender/DetailManager.cpp
        ../xrRender/DetailManager.h
        ../xrRender/DetailManager_CACHE.cpp
        ../xrRender/DetailManager_Decompress.cpp
        ../xrRender/DetailModel.cpp
        ../xrRender/DetailModel.h
)

xray_apply_target_defaults(xrRenderPC_R5)
xray_target_pch(xrRenderPC_R5 "${XRAY_SOURCE_DIR}/xrEngine/stdafx.h" "")

target_include_directories(xrRenderPC_R5
        PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${XRAY_SOURCE_DIR}"
            "${XRAY_SOURCE_DIR}/Include"
            "${XRAY_SOURCE_DIR}/xrCore"
            "${XRAY_SOURCE_DIR}/xrEngine"
)

target_link_libraries(xrRenderPC_R5
        PUBLIC
            xrRenderPC_R5Core
            xrRenderPC_R5ShaderRuntime
            xrCore
            xrSdlPlatformRuntime
        PRIVATE
            xrImageCodec
            xrParticles
            xrProfiler
            xray_source_commit
)
target_compile_definitions(xrRenderPC_R5 PRIVATE XRAY_R5_V1)

xray_target_unity(xrRenderPC_R5ShaderRuntime 0)
xray_target_unity(xrRenderPC_R5Core 0)
xray_target_unity(xrRenderPC_R5 0 PREFIX_HEADER "${XRAY_SOURCE_DIR}/xrEngine/stdafx.h")
