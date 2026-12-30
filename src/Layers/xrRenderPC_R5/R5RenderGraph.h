#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::string_view R5PresentFrameType = "image2d<present_color>";

enum class R5RenderGraphNodeKind : std::uint8_t
{
    Graphics,
    Compute,
    Transfer,
};

struct R5RenderGraphSourceDocument
{
    std::string path;
    std::string contents;
};

struct R5RenderGraphBinding
{
    std::string resource_class;
    std::optional<std::uint32_t> descriptor_count;
    std::vector<std::string> visibility;
    std::optional<std::uint32_t> location;
    std::string load_operation;
    std::string store_operation;
};

struct R5RenderGraphInput
{
    std::string name;
    std::string source;
    std::string type;
    std::string access;
    // The class "device_address" is a buffer that the shader reaches through
    // addresses in other data. The graph then only orders and synchronizes it.
    std::optional<R5RenderGraphBinding> binding;
};

struct R5RenderGraphOutput
{
    std::string name;
    std::string type;
    std::string extent;
    std::string lifetime;
    std::optional<R5RenderGraphBinding> binding;
};

struct R5RenderGraphProgramStage
{
    std::string source;
    std::string entry;
};

struct R5RenderGraphProgram
{
    std::optional<R5RenderGraphProgramStage> vertex;
    std::optional<R5RenderGraphProgramStage> fragment;
    std::optional<R5RenderGraphProgramStage> compute;
};

struct R5RenderGraphWork
{
    std::string source;
    std::string type;
    std::string operation;
    std::string count_source;
    std::optional<std::uint32_t> vertex_count;
    std::optional<std::uint32_t> element_count;
};

struct R5RenderGraphPushConstantValue
{
    std::string name;
    std::string source;
    std::string type;
};

struct R5RenderGraphPushConstants
{
    std::string type;
    std::vector<std::string> visibility;
    std::vector<R5RenderGraphPushConstantValue> values;
};

struct R5RenderGraphPipeline
{
    std::string topology;
    std::string cull;
    std::string front_face;
    std::string depth_test;
    std::optional<bool> depth_write;
    std::optional<bool> blend;
    std::string blend_mode;
};

struct R5RenderGraphNode
{
    std::string source_path;
    std::string id;
    R5RenderGraphNodeKind kind = R5RenderGraphNodeKind::Graphics;
    std::optional<R5RenderGraphProgram> program;
    std::optional<R5RenderGraphWork> work;
    std::vector<R5RenderGraphInput> inputs;
    std::optional<R5RenderGraphPushConstants> push_constants;
    std::vector<R5RenderGraphOutput> outputs;
    std::optional<R5RenderGraphPipeline> pipeline;
};

struct R5RenderGraphRootOutput
{
    std::string name;
    std::string source;
    std::string type;
};

// To find the cause of a flicker: each level is slower and safer than the next.
enum class R5RenderGraphBarriers : std::uint8_t
{
    // Like Separate, and each barrier for shared memory also empties all caches.
    Flush,
    // Each node waits by itself, and has its own render pass.
    Separate,
    // Nodes that need nothing from each other run together.
    Batched,
};

struct R5RenderGraphDescription
{
    std::string name;
    R5RenderGraphBarriers barriers = R5RenderGraphBarriers::Batched;
    std::vector<std::string> node_files;
    std::vector<R5RenderGraphRootOutput> outputs;
    std::vector<R5RenderGraphNode> nodes;
};

struct R5RenderGraphBuiltin
{
    std::string name;
    std::string type;
};

struct R5CompiledRenderGraphNode
{
    std::string id;
    std::string source_path;
    std::size_t description_index = 0;
    // The nodes that must run before it.
    std::vector<std::size_t> dependencies;
};

struct R5CompiledRenderGraph
{
    std::string name;
    std::string frame_source;
    std::string frame_type;
    R5RenderGraphBarriers barriers = R5RenderGraphBarriers::Batched;
    std::vector<R5CompiledRenderGraphNode> nodes;
};

bool parse_r5_render_graph_root(const R5RenderGraphSourceDocument& root,
                                R5RenderGraphDescription& description, std::string& diagnostics);

bool parse_r5_render_graph(const R5RenderGraphSourceDocument& root,
                           const std::vector<R5RenderGraphSourceDocument>& node_documents,
                           R5RenderGraphDescription& description, std::string& diagnostics);

bool compile_r5_render_graph(const R5RenderGraphDescription& description,
                             const std::vector<R5RenderGraphBuiltin>& builtins,
                             R5CompiledRenderGraph& compiled, std::string& diagnostics);

// Nodes in a row that the GPU may run at the same time.
struct R5RenderGraphNodeGroup
{
    // Counts up. All nodes of a batch are compute nodes, or none is.
    std::uint32_t batch = 0;
    // Also counts up. Graphics nodes of a pass draw to the same images one after another.
    std::uint32_t pass = 0;
};

// One element for each compiled node.
std::vector<R5RenderGraphNodeGroup> r5_render_graph_groups(
    const R5RenderGraphDescription& description, const R5CompiledRenderGraph& compiled);
} // namespace xray::render::r5
