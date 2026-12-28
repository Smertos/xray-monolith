#ifdef XR_MODULES
#include <ctype.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5RenderGraphShaderContract.h"
#endif

#include <algorithm>
#include <array>
#include <cctype>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool hlsl_identifier(std::string_view name)
{
    if (name.empty() ||
        (!std::isalpha(static_cast<unsigned char>(name.front())) && name.front() != '_'))
    {
        return false;
    }
    return std::ranges::all_of(name, [](char character) {
        return std::isalnum(static_cast<unsigned char>(character)) || character == '_';
    });
}

std::string include_guard(std::string_view node_id)
{
    std::string guard = "XRAY_R5_NODE_";
    for (const char character : node_id)
    {
        const unsigned char byte = static_cast<unsigned char>(character);
        guard.push_back(std::isalnum(byte) ? static_cast<char>(std::toupper(byte)) : '_');
    }
    guard += "_CONTRACT";
    return guard;
}

std::optional<R5ShaderStage> stage_from_name(std::string_view name)
{
    if (name == "vertex")
        return R5ShaderStage::Vertex;
    if (name == "fragment")
        return R5ShaderStage::Fragment;
    if (name == "compute")
        return R5ShaderStage::Compute;
    return std::nullopt;
}

R5ShaderStageMask program_stage_mask(const R5RenderGraphShaderContract& contract)
{
    R5ShaderStageMask mask = 0;
    for (const auto& stage : contract.stages)
        mask |= r5_shader_stage_bit(stage.stage);
    return mask;
}

bool visibility_mask(const std::vector<std::string>& visibility, R5ShaderStageMask program_stages,
                     R5ShaderStageMask& stages, std::string_view context, std::string& diagnostics)
{
    if (visibility.empty())
    {
        stages = program_stages;
        return true;
    }
    stages = 0;
    for (const std::string& name : visibility)
    {
        const std::optional<R5ShaderStage> stage = stage_from_name(name);
        if (!stage || (program_stages & r5_shader_stage_bit(*stage)) == 0)
        {
            diagnostics = std::string(context) + " references stage '" + name +
                          "' that is not in the node program";
            return false;
        }
        stages |= r5_shader_stage_bit(*stage);
    }
    return true;
}

struct DescriptorClass
{
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    bool unbounded = false;
};

std::optional<DescriptorClass> descriptor_class(std::string_view name)
{
    if (name == "sampler")
        return DescriptorClass{R5SpirvDescriptorKind::Sampler, false};
    if (name == "sampler_array")
        return DescriptorClass{R5SpirvDescriptorKind::Sampler, true};
    if (name == "sampled_image")
        return DescriptorClass{R5SpirvDescriptorKind::SampledImage, false};
    if (name == "sampled_image_array")
        return DescriptorClass{R5SpirvDescriptorKind::SampledImage, true};
    if (name == "combined_image_sampler")
        return DescriptorClass{R5SpirvDescriptorKind::CombinedImageSampler, false};
    if (name == "storage_image")
        return DescriptorClass{R5SpirvDescriptorKind::StorageImage, false};
    if (name == "uniform_buffer")
        return DescriptorClass{R5SpirvDescriptorKind::UniformBuffer, false};
    if (name == "storage_buffer")
        return DescriptorClass{R5SpirvDescriptorKind::StorageBuffer, false};
    return std::nullopt;
}

bool builtin_source(std::string_view source)
{
    return source.starts_with("builtin.");
}

std::optional<std::uint32_t> shared_descriptor_set(
    std::string_view semantic_source, bool variable_descriptor_count,
    std::string_view resource_name, std::string& diagnostics)
{
    if (!builtin_source(semantic_source))
    {
        if (variable_descriptor_count)
        {
            diagnostics = "Shader resource '" + std::string(resource_name) +
                          "' cannot declare a graph-local unbounded descriptor array";
            return std::nullopt;
        }
        return 2U;
    }

    if (variable_descriptor_count)
        return 1U;

    if (semantic_source == "builtin.scene.materialSamplers")
        return 1U;

    if (semantic_source.starts_with("builtin.frame.") ||
        semantic_source.starts_with("builtin.settings.") ||
        semantic_source.starts_with("builtin.engine.") ||
        semantic_source.starts_with("builtin.environment."))
    {
        return 0U;
    }

    // Set 0 is a per-frame scene view. It may point at persistent mega-buffers,
    // but its table/range selection is double-buffered with the frame. Set 1
    // remains the independently updated bindless texture/sampler heap.
    return 0U;
}

bool add_binding(std::string_view resource_name, std::string_view semantic_source,
                 const R5RenderGraphBinding& binding, R5ShaderStageMask program_stages,
                 std::vector<R5RenderGraphShaderBindingContract>& bindings,
                 std::string& diagnostics)
{
    if (!hlsl_identifier(resource_name))
    {
        diagnostics = "Shader resource name '" + std::string(resource_name) +
                      "' is not a valid HLSL identifier";
        return false;
    }
    if (std::ranges::any_of(bindings, [&](const auto& existing) {
            return existing.resource_name == resource_name;
        }))
    {
        diagnostics = "Shader resource name '" + std::string(resource_name) + "' is duplicated";
        return false;
    }
    const std::optional<DescriptorClass> descriptor = descriptor_class(binding.resource_class);
    if (!descriptor)
    {
        diagnostics = "Shader resource '" + std::string(resource_name) +
                      "' uses unsupported descriptor class '" + binding.resource_class + "'";
        return false;
    }

    R5RenderGraphShaderBindingContract generated;
    generated.resource_name = resource_name;
    generated.semantic_source = semantic_source;
    generated.kind = descriptor->kind;
    generated.array_count = binding.descriptor_count.value_or(descriptor->unbounded ? 0U : 1U);
    const bool variable_descriptor_count = generated.array_count == 0U;
    const std::optional<std::uint32_t> descriptor_set = shared_descriptor_set(
        semantic_source, variable_descriptor_count, resource_name, diagnostics);
    if (!descriptor_set)
        return false;
    generated.descriptor_set = *descriptor_set;
    if (!visibility_mask(binding.visibility, program_stages, generated.stages,
                         "Shader resource '" + std::string(resource_name) + "'", diagnostics))
    {
        return false;
    }
    bindings.push_back(std::move(generated));
    return true;
}

bool add_program_stages(const R5RenderGraphNode& node, R5RenderGraphShaderContract& contract,
                        std::string& diagnostics)
{
    if (!node.program)
    {
        diagnostics = "Node '" + node.id + "' has no shader program";
        return false;
    }
    const auto add = [&](const std::optional<R5RenderGraphProgramStage>& source,
                         R5ShaderStage stage) {
        if (source)
            contract.stages.push_back({stage, source->entry});
    };
    add(node.program->vertex, R5ShaderStage::Vertex);
    add(node.program->fragment, R5ShaderStage::Fragment);
    add(node.program->compute, R5ShaderStage::Compute);
    if (contract.stages.empty())
    {
        diagnostics = "Node '" + node.id + "' has no executable shader stages";
        return false;
    }
    if (std::ranges::any_of(contract.stages,
                            [](const auto& stage) { return stage.entry_point.empty(); }))
    {
        diagnostics = "Node '" + node.id + "' has an empty shader entry point";
        return false;
    }
    return true;
}

// A color attachment is a fragment output whether the node creates it or
// continues one that an earlier node wrote.
bool add_color_output(const std::string& name, const R5RenderGraphBinding& binding,
                      R5ShaderStageMask program_stages, R5RenderGraphShaderContract& contract,
                      std::string& diagnostics)
{
    if ((program_stages & r5_shader_stage_bit(R5ShaderStage::Fragment)) == 0)
    {
        diagnostics = "Color output '" + name + "' requires a fragment shader stage";
        return false;
    }
    if (!binding.visibility.empty() &&
        binding.visibility != std::vector<std::string>{"fragment"})
    {
        diagnostics = "Color output '" + name + "' visibility must be fragment-only";
        return false;
    }
    if (!binding.location)
    {
        diagnostics = "Color output '" + name + "' has no attachment location";
        return false;
    }
    if (!hlsl_identifier(name) ||
        std::ranges::any_of(contract.color_outputs, [&](const auto& existing) {
            return existing.name == name ||
                   existing.location == *binding.location;
        }))
    {
        diagnostics =
            "Color output '" + name + "' has an invalid name or duplicate location";
        return false;
    }
    contract.color_outputs.push_back({name, *binding.location});
    return true;
}

const char* stage_name(R5ShaderStage stage)
{
    switch (stage)
    {
    case R5ShaderStage::Vertex:
        return "vertex";
    case R5ShaderStage::TessellationControl:
        return "tessellation control";
    case R5ShaderStage::TessellationEvaluation:
        return "tessellation evaluation";
    case R5ShaderStage::Geometry:
        return "geometry";
    case R5ShaderStage::Fragment:
        return "fragment";
    case R5ShaderStage::Compute:
        return "compute";
    }
    return "unknown";
}

std::string generated_hlsl(const R5RenderGraphShaderContract& contract)
{
    const std::string guard = include_guard(contract.node_id);
    std::string source = "#ifndef " + guard + "\n#define " + guard + "\n";
    for (const auto& binding : contract.bindings)
    {
        source += "#define XRAY_R5_BINDING_" + binding.resource_name +
                  " [[vk::binding(" + std::to_string(binding.binding) + ", " +
                  std::to_string(binding.descriptor_set) + ")]]\n";
    }
    for (const auto& output : contract.color_outputs)
    {
        source += "#define XRAY_R5_COLOR_OUTPUT_" + output.name + " [[vk::location(" +
                  std::to_string(output.location) + ")]]\n";
        if (contract.dual_source_blend)
        {
            source += "#define XRAY_R5_DESTINATION_FACTOR_" + output.name + " [[vk::location(" +
                      std::to_string(output.location) + "), vk::index(1)]]\n";
        }
    }
    if (!contract.push_constant_members.empty())
        source += "#define XRAY_R5_PUSH_CONSTANT [[vk::push_constant]]\n";
    source += "#endif\n";
    return source;
}
} // namespace

bool build_r5_render_graph_shader_contract(const R5RenderGraphNode& node,
                                           R5RenderGraphShaderContract& contract,
                                           std::string& diagnostics)
{
    R5RenderGraphShaderContract candidate;
    candidate.node_id = node.id;
    diagnostics.clear();
    if (node.id.empty())
    {
        diagnostics = "Cannot generate a shader contract for an unnamed node";
        return false;
    }
    if (!add_program_stages(node, candidate, diagnostics))
        return false;
    const R5ShaderStageMask program_stages = program_stage_mask(candidate);

    for (const R5RenderGraphInput& input : node.inputs)
    {
        if (!input.binding)
        {
            diagnostics = "Shader input '" + input.name + "' has no binding contract";
            return false;
        }
        if (input.binding->resource_class == "execution" ||
            input.binding->resource_class == "depth_attachment")
            continue;
        if (input.binding->resource_class == "color_attachment")
        {
            if (!add_color_output(input.name, *input.binding, program_stages, candidate,
                                  diagnostics))
                return false;
            continue;
        }
        if (!add_binding(input.name, input.source, *input.binding, program_stages,
                         candidate.bindings, diagnostics))
        {
            return false;
        }
    }
    for (const R5RenderGraphOutput& output : node.outputs)
    {
        if (!output.binding)
        {
            diagnostics = "Shader output '" + output.name + "' has no binding contract";
            return false;
        }
        if (output.binding->resource_class == "color_attachment")
        {
            if (!add_color_output(output.name, *output.binding, program_stages, candidate,
                                  diagnostics))
                return false;
            continue;
        }
        if (output.binding->resource_class == "depth_attachment" ||
            output.binding->resource_class == "execution")
        {
            continue;
        }
        if (!add_binding(output.name, node.id + "." + output.name, *output.binding, program_stages,
                         candidate.bindings, diagnostics))
        {
            return false;
        }
    }

    std::ranges::sort(candidate.bindings, {}, [](const auto& binding) {
        return std::pair{binding.descriptor_set, binding.resource_name};
    });
    std::array<std::uint32_t, 3> next_binding = {};
    for (auto& binding : candidate.bindings)
        binding.binding = next_binding[binding.descriptor_set]++;
    std::ranges::sort(candidate.color_outputs, {}, &R5RenderGraphColorOutputContract::location);
    candidate.dual_source_blend =
        node.pipeline && node.pipeline->blend_mode == "dual_source";
    if (candidate.dual_source_blend && candidate.color_outputs.size() != 1)
    {
        diagnostics =
            "Node '" + node.id + "' must have exactly one color attachment for dual-source blending";
        return false;
    }

    if (node.push_constants)
    {
        if (node.push_constants->values.empty() ||
            !visibility_mask(node.push_constants->visibility, program_stages,
                             candidate.push_constant_stages, "Push constants", diagnostics))
        {
            if (diagnostics.empty())
                diagnostics = "Push constants must declare at least one value";
            return false;
        }
        for (const R5RenderGraphPushConstantValue& value : node.push_constants->values)
        {
            if (!hlsl_identifier(value.name) ||
                std::ranges::find(candidate.push_constant_members, value.name) !=
                    candidate.push_constant_members.end())
            {
                diagnostics = "Push-constant member '" + value.name +
                              "' is not a unique valid HLSL identifier";
                return false;
            }
            candidate.push_constant_members.push_back(value.name);
        }
    }

    candidate.generated_hlsl = generated_hlsl(candidate);

    contract = std::move(candidate);
    return true;
}

bool link_r5_render_graph_shader_contracts(std::vector<R5RenderGraphShaderContract>& contracts,
                                           std::string& diagnostics)
{
    struct SharedBinding
    {
        std::string semantic_source;
        std::uint32_t descriptor_set = 0;
        R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
        std::uint32_t array_count = 1;
        std::uint32_t binding = 0;
    };

    diagnostics.clear();
    auto candidate = contracts;
    std::vector<SharedBinding> shared;
    for (const auto& contract : candidate)
    {
        for (const auto& binding : contract.bindings)
        {
            if (binding.descriptor_set > 1U)
                continue;
            const auto existing = std::ranges::find_if(shared, [&](const auto& value) {
                return value.semantic_source == binding.semantic_source;
            });
            if (existing == shared.end())
            {
                shared.push_back({binding.semantic_source, binding.descriptor_set, binding.kind,
                                  binding.array_count, 0U});
                continue;
            }
            if (existing->descriptor_set != binding.descriptor_set ||
                existing->kind != binding.kind || existing->array_count != binding.array_count)
            {
                diagnostics = "Shared shader semantic '" + binding.semantic_source +
                              "' has incompatible descriptor declarations";
                return false;
            }
        }
    }

    std::ranges::sort(shared, {}, [](const auto& value) {
        return std::pair{value.descriptor_set, value.semantic_source};
    });
    std::array<std::uint32_t, 2> next_binding = {};
    for (auto& binding : shared)
        binding.binding = next_binding[binding.descriptor_set]++;

    for (auto& contract : candidate)
    {
        for (auto& binding : contract.bindings)
        {
            if (binding.descriptor_set > 1U)
                continue;
            const auto linked = std::ranges::find_if(shared, [&](const auto& value) {
                return value.semantic_source == binding.semantic_source;
            });
            binding.binding = linked->binding;
        }
        std::ranges::sort(contract.bindings, {}, [](const auto& binding) {
            return std::pair{binding.descriptor_set, binding.binding};
        });
        for (std::size_t index = 1; index < contract.bindings.size(); ++index)
        {
            const auto& previous = contract.bindings[index - 1];
            const auto& current = contract.bindings[index];
            if (previous.descriptor_set == current.descriptor_set &&
                previous.binding == current.binding)
            {
                diagnostics = "Node '" + contract.node_id + "' declares shared semantic '" +
                              current.semantic_source + "' more than once";
                return false;
            }
        }
        contract.generated_hlsl = generated_hlsl(contract);
    }

    contracts = std::move(candidate);
    return true;
}

bool validate_r5_render_graph_shader_contract(const R5RenderGraphShaderContract& contract,
                                              std::span<const R5SpirvMetadata> stages,
                                              std::string& diagnostics)
{
    diagnostics.clear();
    for (const R5RenderGraphShaderStageContract& expected_stage : contract.stages)
    {
        const auto matches = std::ranges::count_if(stages, [&](const R5SpirvMetadata& metadata) {
            return metadata.stage == expected_stage.stage;
        });
        if (matches != 1)
        {
            diagnostics = "Node '" + contract.node_id + "' requires exactly one " +
                          stage_name(expected_stage.stage) + " SPIR-V module";
            return false;
        }
    }
    if (stages.size() != contract.stages.size())
    {
        diagnostics = "Node '" + contract.node_id + "' has an undeclared SPIR-V stage";
        return false;
    }

    for (const R5SpirvMetadata& metadata : stages)
    {
        if (!metadata.stage)
        {
            diagnostics = "Node '" + contract.node_id + "' has SPIR-V metadata without a stage";
            return false;
        }
        const auto expected_stage = std::ranges::find_if(
            contract.stages, [&](const auto& stage) { return stage.stage == *metadata.stage; });
        if (expected_stage == contract.stages.end())
        {
            diagnostics = "Node '" + contract.node_id + "' has an undeclared " +
                          stage_name(*metadata.stage) + " SPIR-V stage";
            return false;
        }
        if (metadata.entry_point != expected_stage->entry_point)
        {
            diagnostics = "Node '" + contract.node_id + "' " + stage_name(*metadata.stage) +
                          " entry point mismatch; expected '" + expected_stage->entry_point +
                          "', reflected '" + metadata.entry_point + "'";
            return false;
        }
        const R5ShaderStageMask stage_bit = r5_shader_stage_bit(*metadata.stage);
        for (const R5SpirvDescriptor& descriptor : metadata.descriptors)
        {
            const auto expected = std::ranges::find_if(contract.bindings, [&](const auto& binding) {
                return binding.descriptor_set == descriptor.descriptor_set &&
                       binding.binding == descriptor.binding && (binding.stages & stage_bit) != 0;
            });
            if (expected == contract.bindings.end())
            {
                diagnostics = "Node '" + contract.node_id + "' has undeclared descriptor at set " +
                              std::to_string(descriptor.descriptor_set) + " binding " +
                              std::to_string(descriptor.binding);
                return false;
            }
            if (expected->resource_name != descriptor.name || expected->kind != descriptor.kind ||
                expected->array_count != descriptor.array_count)
            {
                diagnostics = "Node '" + contract.node_id + "' descriptor '" +
                              expected->resource_name + "' does not match reflected SPIR-V";
                return false;
            }
        }
        for (const auto& expected : contract.bindings)
        {
            if ((expected.stages & stage_bit) == 0)
                continue;
            const bool found =
                std::ranges::any_of(metadata.descriptors, [&](const auto& descriptor) {
                    return expected.descriptor_set == descriptor.descriptor_set &&
                           expected.binding == descriptor.binding;
                });
            if (!found)
            {
                diagnostics = "Node '" + contract.node_id + "' is missing descriptor '" +
                              expected.resource_name + "' in its " + stage_name(*metadata.stage) +
                              " SPIR-V module";
                return false;
            }
        }
        const std::size_t expected_descriptor_count =
            std::ranges::count_if(contract.bindings, [&](const auto& binding) {
                return (binding.stages & stage_bit) != 0;
            });
        if (metadata.descriptors.size() != expected_descriptor_count)
        {
            diagnostics = "Node '" + contract.node_id + "' " + stage_name(*metadata.stage) +
                          " descriptor count does not match JSON";
            return false;
        }

        const bool expects_push_constants = (contract.push_constant_stages & stage_bit) != 0;
        if (expects_push_constants)
        {
            if (metadata.push_constants.size() != 1 ||
                metadata.push_constants[0].members.size() != contract.push_constant_members.size())
            {
                diagnostics =
                    "Node '" + contract.node_id + "' push-constant range does not match JSON";
                return false;
            }
            for (std::size_t index = 0; index != contract.push_constant_members.size(); ++index)
            {
                if (metadata.push_constants[0].members[index].name !=
                    contract.push_constant_members[index])
                {
                    diagnostics = "Node '" + contract.node_id + "' push-constant member mismatch";
                    return false;
                }
            }
        }
        else if (!metadata.push_constants.empty())
        {
            diagnostics =
                "Node '" + contract.node_id + "' has push constants in an undeclared stage";
            return false;
        }

        if (*metadata.stage == R5ShaderStage::Fragment)
        {
            std::vector<R5SpirvInterfaceVariable> outputs;
            std::ranges::copy_if(metadata.interface_variables, std::back_inserter(outputs),
                                 [](const auto& variable) {
                                     return variable.storage_class == R5SpirvStorageClass::Output;
                                 });
            const std::size_t expected_outputs =
                contract.color_outputs.size() + (contract.dual_source_blend ? 1U : 0U);
            if (outputs.size() != expected_outputs)
            {
                diagnostics =
                    "Node '" + contract.node_id + "' fragment output count does not match JSON";
                return false;
            }
            for (const auto& output : contract.color_outputs)
            {
                const bool found = std::ranges::any_of(outputs, [&](const auto& reflected) {
                    return reflected.location == output.location && reflected.component == 0 &&
                           reflected.index == 0;
                });
                if (!found)
                {
                    diagnostics = "Node '" + contract.node_id + "' color output '" + output.name +
                                  "' at location " + std::to_string(output.location) +
                                  " does not match reflected SPIR-V; reflected outputs:";
                    for (const auto& reflected : outputs)
                    {
                        diagnostics += " '" + reflected.name + "'@" +
                                       std::to_string(reflected.location) + "." +
                                       std::to_string(reflected.component);
                    }
                    return false;
                }
            }
            if (contract.dual_source_blend &&
                std::ranges::none_of(outputs, [&](const auto& reflected) {
                    return reflected.location == contract.color_outputs[0].location &&
                           reflected.component == 0 && reflected.index == 1;
                }))
            {
                diagnostics = "Node '" + contract.node_id +
                              "' has no destination factor output for dual-source blending";
                return false;
            }
        }
    }
    return true;
}
} // namespace xray::render::r5
