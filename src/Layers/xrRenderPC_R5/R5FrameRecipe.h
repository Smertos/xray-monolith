#pragma once

#ifndef XR_MODULES
#include <vulkan/vulkan.h>
#endif

#include <cstdint>
#include <string>
#include <vector>

namespace xray::render::r5
{
enum class R5FrameResource : std::uint8_t
{
    DepthCoverage,
    PositionNormalMaterial,
    AlbedoGloss,
    LightAccumulator,
    VolumetricContribution,
    SceneColor,
    LuminancePyramid,
    LuminanceHistory,
    FinalSdr,
    Count,
};

enum class R5FrameResourceLifetime : std::uint8_t
{
    Extent,
    History,
};

enum class R5FrameAccess : std::uint8_t
{
    Read,
    Write,
    ReadWrite,
};

enum class R5FrameHistoryRole : std::uint8_t
{
    None,
    Previous,
    Current,
};

enum class R5FramePassKind : std::uint8_t
{
    Graphics,
    Compute,
    Transfer,
    Present,
};

struct R5FrameResourceDeclaration
{
    R5FrameResource semantic = R5FrameResource::DepthCoverage;
    R5FrameResourceLifetime lifetime = R5FrameResourceLifetime::Extent;
    VkImageLayout initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout final_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool externally_produced = false;
};

struct R5FrameResourceUse
{
    R5FrameResource resource = R5FrameResource::DepthCoverage;
    R5FrameAccess access = R5FrameAccess::Read;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
    R5FrameHistoryRole history = R5FrameHistoryRole::None;
    bool discard_previous = false;
};

struct R5FramePass
{
    std::string name;
    R5FramePassKind kind = R5FramePassKind::Graphics;
    bool dynamic_rendering = false;
    std::vector<R5FrameResourceUse> uses;
};

struct R5FrameRecipe
{
    std::vector<R5FrameResourceDeclaration> resources;
    std::vector<R5FramePass> passes;
};

struct R5FrameBarrier
{
    R5FrameResource resource = R5FrameResource::DepthCoverage;
    R5FrameHistoryRole history = R5FrameHistoryRole::None;
    VkPipelineStageFlags2 source_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 source_access_mask = VK_ACCESS_2_NONE;
    VkPipelineStageFlags2 destination_stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 destination_access_mask = VK_ACCESS_2_NONE;
    VkImageLayout old_layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageLayout new_layout = VK_IMAGE_LAYOUT_UNDEFINED;
};

struct R5CompiledFramePass
{
    std::string name;
    R5FramePassKind kind = R5FramePassKind::Graphics;
    bool dynamic_rendering = false;
    std::vector<R5FrameBarrier> barriers;
};

struct R5CompiledFrameRecipe
{
    std::vector<R5CompiledFramePass> passes;
    std::vector<R5FrameBarrier> final_barriers;
};

const char* r5_frame_resource_name(R5FrameResource resource) noexcept;
const R5FrameResourceDeclaration* find_r5_frame_resource(const R5FrameRecipe& recipe,
                                                         R5FrameResource resource) noexcept;
R5FrameRecipe r5_unlit_frame_recipe();
bool compile_r5_frame_recipe(const R5FrameRecipe& recipe, R5CompiledFrameRecipe& compiled,
                             std::string& diagnostics);
} // namespace xray::render::r5
