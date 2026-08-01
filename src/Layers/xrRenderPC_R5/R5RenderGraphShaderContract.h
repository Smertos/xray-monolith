#pragma once

#include "R5ProgramLayout.h"
#include "R5RenderGraph.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphShaderStageContract
{
    R5ShaderStage stage = R5ShaderStage::Vertex;
    std::string entry_point;
};

struct R5RenderGraphShaderBindingContract
{
    std::string resource_name;
    std::string semantic_source;
    std::uint32_t descriptor_set = 0;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    std::uint32_t array_count = 1;
    R5ShaderStageMask stages = 0;
};

struct R5RenderGraphColorOutputContract
{
    std::string name;
    std::uint32_t location = 0;
};

struct R5RenderGraphShaderContract
{
    std::string node_id;
    std::vector<R5RenderGraphShaderStageContract> stages;
    std::vector<R5RenderGraphShaderBindingContract> bindings;
    std::vector<std::string> push_constant_members;
    R5ShaderStageMask push_constant_stages = 0;
    std::vector<R5RenderGraphColorOutputContract> color_outputs;
    std::string generated_hlsl;
};

bool build_r5_render_graph_shader_contract(const R5RenderGraphNode& node,
                                           R5RenderGraphShaderContract& contract,
                                           std::string& diagnostics);

bool validate_r5_render_graph_shader_contract(const R5RenderGraphShaderContract& contract,
                                              std::span<const R5SpirvMetadata> stages,
                                              std::string& diagnostics);
} // namespace xray::render::r5
