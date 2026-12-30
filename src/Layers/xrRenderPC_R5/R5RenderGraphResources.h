#pragma once

#include "R5RenderGraphLayout.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphExtent2D
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    bool operator==(const R5RenderGraphExtent2D&) const = default;
};

enum class R5RenderGraphImageFormat : std::uint8_t
{
    Rg8Unorm,
    Rgba8Unorm,
    Rg16Float,
    Rgba16Float,
    D32Float,
    ExternalSampled,
    ExternalPresent,
};

enum class R5RenderGraphImageLifetime : std::uint8_t
{
    Transient,
    // One image for all frames in flight, which keeps its contents.
    Persistent,
    External,
};

enum R5RenderGraphImageUsage : std::uint32_t
{
    R5RenderGraphImageColorAttachment = 1U << 0U,
    R5RenderGraphImageSampled = 1U << 1U,
    R5RenderGraphImageStorage = 1U << 2U,
    R5RenderGraphImageDepthAttachment = 1U << 3U,
};

enum class R5RenderGraphBufferLifetime : std::uint8_t
{
    Transient,
    Persistent,
    External,
};

enum R5RenderGraphBufferUsage : std::uint32_t
{
    R5RenderGraphBufferStorage = 1U << 0U,
    R5RenderGraphBufferIndirect = 1U << 1U,
    R5RenderGraphBufferTransferDestination = 1U << 2U,
};

struct R5RenderGraphBufferResourcePlan
{
    std::string source;
    std::string type;
    R5RenderGraphBufferLifetime lifetime =
        R5RenderGraphBufferLifetime::Transient;
    std::uint32_t usage = 0;
    std::uint32_t element_size = 0;
    std::uint32_t element_capacity = 0;
    // Positions of the first and last node that use it, in execution order.
    std::uint32_t first_node = 0;
    std::uint32_t last_node = std::numeric_limits<std::uint32_t>::max();

    bool operator==(const R5RenderGraphBufferResourcePlan&) const = default;
};

struct R5RenderGraphBufferDescriptorPlan
{
    std::string node_id;
    std::string source;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::StorageBuffer;
    std::uint32_t descriptor_set = 2;

    bool operator==(const R5RenderGraphBufferDescriptorPlan&) const = default;
};

struct R5RenderGraphImageResourcePlan
{
    std::string source;
    std::string type;
    R5RenderGraphImageFormat format = R5RenderGraphImageFormat::Rgba16Float;
    R5RenderGraphImageLifetime lifetime = R5RenderGraphImageLifetime::Transient;
    std::uint32_t usage = 0;
    R5RenderGraphExtent2D extent = {};
    // Positions of the first and last node that use it, in execution order.
    std::uint32_t first_node = 0;
    std::uint32_t last_node = std::numeric_limits<std::uint32_t>::max();

    bool operator==(const R5RenderGraphImageResourcePlan&) const = default;
};

struct R5RenderGraphImageDescriptorPlan
{
    std::string node_id;
    std::string source;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::SampledImage;
    std::uint32_t descriptor_set = 2;

    bool operator==(const R5RenderGraphImageDescriptorPlan&) const = default;
};

struct R5RenderGraphResourcePlan
{
    std::vector<R5RenderGraphImageResourcePlan> images;
    std::vector<R5RenderGraphImageDescriptorPlan> image_descriptors;
    std::vector<R5RenderGraphBufferResourcePlan> buffers;
    std::vector<R5RenderGraphBufferDescriptorPlan> buffer_descriptors;
    // Empty if the scene has the size of the screen. See scale_r5_render_graph_scene.
    R5RenderGraphExtent2D scene_extent = {};

    bool operator==(const R5RenderGraphResourcePlan&) const = default;
};

bool build_r5_render_graph_resource_plan(
    const R5RenderGraphDescription& description,
    const R5CompiledRenderGraph& compiled,
    const R5RenderGraphLayoutPlan& layout,
    R5RenderGraphResourcePlan& plan, std::string& diagnostics);
} // namespace xray::render::r5
