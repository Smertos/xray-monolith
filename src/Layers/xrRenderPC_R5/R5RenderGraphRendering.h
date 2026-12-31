#pragma once

#include "R5GameplayScene.h"
#include "R5RenderGraphResources.h"

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>
#include <optional>

namespace xray::render::r5
{
enum class R5RenderGraphGraphicsOperation : std::uint8_t
{
    Fullscreen,
    DrawIndirect,
    // With the index buffer of the scene, like the next two.
    DrawIndexedIndirect,
    DrawOrdered,
    DrawProcedural,
    DrawUi,
};

enum class R5RenderGraphBlendMode : std::uint8_t
{
    Alpha,
    // source0 + destination * source1, so that one ordered pass can mix draws
    // with different blend equations.
    DualSource,
    Additive,
};

struct R5RenderGraphPipelineStagePlan
{
    R5ShaderStage stage = R5ShaderStage::Vertex;
    std::string source_identity;
    std::string entry_point;
    std::vector<std::byte> spirv;

    bool operator==(const R5RenderGraphPipelineStagePlan&) const = default;
};

struct R5RenderGraphColorAttachmentPlan
{
    std::string source;
    std::uint32_t location = 0;
    R5RenderGraphImageFormat format = R5RenderGraphImageFormat::Rgba16Float;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    bool operator==(const R5RenderGraphColorAttachmentPlan&) const = default;
};

struct R5RenderGraphDepthAttachmentPlan
{
    std::string source;
    R5RenderGraphImageFormat format = R5RenderGraphImageFormat::D32Float;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    bool operator==(const R5RenderGraphDepthAttachmentPlan&) const = default;
};

struct R5RenderGraphGraphicsNodePlan
{
    std::string node_id;
    R5RenderGraphGraphicsOperation operation =
        R5RenderGraphGraphicsOperation::Fullscreen;
    std::string work_source;
    std::string work_count_source;
    R5OrderedStream ordered_stream = R5OrderedStream::None;
    std::uint32_t vertex_count = 3;
    std::vector<R5RenderGraphPipelineStagePlan> stages;
    std::vector<R5RenderGraphColorAttachmentPlan> color_attachments;
    std::optional<R5RenderGraphDepthAttachmentPlan> depth_attachment;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkCullModeFlags cull_mode = VK_CULL_MODE_NONE;
    VkFrontFace front_face = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    bool depth_test_enable = false;
    bool depth_write_enable = false;
    VkCompareOp depth_compare_operation = VK_COMPARE_OP_ALWAYS;
    bool blend_enable = false;
    R5RenderGraphBlendMode blend_mode = R5RenderGraphBlendMode::Alpha;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    R5RenderGraphExtent2D extent = {};

    bool operator==(const R5RenderGraphGraphicsNodePlan&) const = default;
};

// What the groups of a compute node share.
enum class R5RenderGraphComputeWork : std::uint8_t
{
    // 64 elements each, or the draws if the node has no number of elements.
    Elements,
    // One skin batch of the frame each.
    SkinBatches,
    // One run of grass blades each.
    GrassRuns,
    // A square of the scene each, R5RenderGraphTilePixels wide.
    FrameTiles
};
inline constexpr std::uint32_t R5RenderGraphTilePixels = 16;

struct R5RenderGraphComputeNodePlan
{
    std::string node_id;
    R5RenderGraphPipelineStagePlan stage;
    std::uint32_t element_count = 0;
    std::uint32_t view_index = 0;
    R5RenderGraphComputeWork work = R5RenderGraphComputeWork::Elements;

    bool operator==(const R5RenderGraphComputeNodePlan&) const = default;
};

struct R5RenderGraphRenderingPlan
{
    std::vector<R5RenderGraphGraphicsNodePlan> nodes;
    std::vector<R5RenderGraphComputeNodePlan> compute_nodes;

    bool operator==(const R5RenderGraphRenderingPlan&) const = default;
};

struct R5RenderGraphVulkanComputeNodePlan
{
    std::string node_id;
    R5RenderGraphPipelineStagePlan stage;
    std::uint32_t element_count = 0;
    std::uint32_t view_index = 0;
    R5RenderGraphComputeWork work = R5RenderGraphComputeWork::Elements;

    bool operator==(const R5RenderGraphVulkanComputeNodePlan&) const = default;
};

struct R5RenderGraphVulkanColorAttachmentPlan
{
    std::string source;
    std::uint32_t location = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    bool operator==(
        const R5RenderGraphVulkanColorAttachmentPlan&) const = default;
};

struct R5RenderGraphVulkanDepthAttachmentPlan
{
    std::string source;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkAttachmentLoadOp load_operation = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store_operation = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkImageLayout layout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;

    bool operator==(const R5RenderGraphVulkanDepthAttachmentPlan&) const = default;
};

struct R5RenderGraphVulkanGraphicsNodePlan
{
    std::string node_id;
    R5RenderGraphGraphicsOperation operation =
        R5RenderGraphGraphicsOperation::Fullscreen;
    std::string work_source;
    std::string work_count_source;
    R5OrderedStream ordered_stream = R5OrderedStream::None;
    std::uint32_t vertex_count = 3;
    VkRect2D render_area = {};
    std::vector<R5RenderGraphPipelineStagePlan> stages;
    std::vector<R5RenderGraphVulkanColorAttachmentPlan> color_attachments;
    std::optional<R5RenderGraphVulkanDepthAttachmentPlan> depth_attachment;
    std::vector<VkFormat> color_attachment_formats;
    VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkCullModeFlags cull_mode = VK_CULL_MODE_NONE;
    VkFrontFace front_face = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    bool depth_test_enable = false;
    bool depth_write_enable = false;
    VkCompareOp depth_compare_operation = VK_COMPARE_OP_ALWAYS;
    bool blend_enable = false;
    R5RenderGraphBlendMode blend_mode = R5RenderGraphBlendMode::Alpha;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;

    bool operator==(
        const R5RenderGraphVulkanGraphicsNodePlan& other) const
    {
            return node_id == other.node_id && operation == other.operation &&
            work_source == other.work_source &&
            work_count_source == other.work_count_source &&
            ordered_stream == other.ordered_stream &&
            vertex_count == other.vertex_count &&
            render_area.offset.x == other.render_area.offset.x &&
            render_area.offset.y == other.render_area.offset.y &&
            render_area.extent.width == other.render_area.extent.width &&
            render_area.extent.height == other.render_area.extent.height &&
            stages == other.stages &&
            color_attachments == other.color_attachments &&
            depth_attachment == other.depth_attachment &&
            color_attachment_formats == other.color_attachment_formats &&
            topology == other.topology && cull_mode == other.cull_mode &&
            front_face == other.front_face &&
            depth_test_enable == other.depth_test_enable &&
            depth_write_enable == other.depth_write_enable &&
            depth_compare_operation == other.depth_compare_operation &&
            blend_enable == other.blend_enable &&
            blend_mode == other.blend_mode && samples == other.samples;
    }
};

struct R5RenderGraphVulkanRenderingPlan
{
    std::vector<R5RenderGraphVulkanGraphicsNodePlan> nodes;
    std::vector<R5RenderGraphVulkanComputeNodePlan> compute_nodes;

    bool operator==(const R5RenderGraphVulkanRenderingPlan&) const = default;
};

bool build_r5_render_graph_rendering_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphResourcePlan& resources,
    std::span<const R5RenderGraphShaderArtifact> artifacts,
    R5RenderGraphRenderingPlan& plan, std::string& diagnostics);
// Gives a depth image, and the passes that draw into it, another size than the graph
// file does.
void resize_r5_render_graph_depth_image(std::string_view source, R5RenderGraphExtent2D extent,
    R5RenderGraphResourcePlan& resources, R5RenderGraphRenderingPlan& plan);

// Finishes a scene that is smaller than the screen. The pass that writes the screen
// enlarges its image.
inline constexpr std::string_view R5ScaledSceneNode = "gameplay_scaled_scene";
// Gives every image with the size of the frame another size, except those of the UI. An
// empty size is that of the screen. A graph without R5ScaledSceneNode stays as it is.
void scale_r5_render_graph_scene(R5RenderGraphExtent2D scene, R5RenderGraphResourcePlan& resources,
    R5RenderGraphRenderingPlan& plan);
bool resolve_r5_render_graph_vulkan_rendering_plan(
    const R5RenderGraphRenderingPlan& plan, VkExtent2D extent,
    VkFormat external_present_format,
    R5RenderGraphVulkanRenderingPlan& resolved, std::string& diagnostics);
} // namespace xray::render::r5
