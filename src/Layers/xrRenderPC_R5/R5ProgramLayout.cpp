#ifdef XR_MODULES
#include <locale.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5ProgramLayout.h"
#endif

#include <algorithm>

namespace xray::render::r5
{
namespace
{
bool same_block_layout(const R5SpirvDescriptor& left, const R5SpirvDescriptor& right)
{
    if (left.block_size != right.block_size || left.members.size() != right.members.size())
        return false;
    for (std::size_t index = 0; index != left.members.size(); ++index)
    {
        if (left.members[index].offset != right.members[index].offset ||
            left.members[index].size != right.members[index].size)
            return false;
    }
    return true;
}

bool compatible(const R5SpirvDescriptor& left, const R5SpirvDescriptor& right)
{
    return left.kind == right.kind && left.array_count == right.array_count &&
           same_block_layout(left, right);
}

void binding_diagnostic(std::string& diagnostics, const char* prefix, std::uint32_t descriptor_set,
                        std::uint32_t binding)
{
    diagnostics = prefix;
    diagnostics += " set ";
    diagnostics += std::to_string(descriptor_set);
    diagnostics += " binding ";
    diagnostics += std::to_string(binding);
}
} // namespace

bool build_r5_program_layout(std::span<const R5SpirvMetadata> stages,
                             std::span<const R5RequiredProgramResource> required_resources,
                             R5ProgramLayout& layout, std::string& diagnostics)
{
    layout = {};
    diagnostics.clear();
    for (const R5SpirvMetadata& metadata : stages)
    {
        if (!metadata.stage || metadata.entry_point.empty())
        {
            diagnostics = "SPIR-V stage metadata has no entry point";
            return false;
        }
        const R5ShaderStageMask stage_bit = r5_shader_stage_bit(*metadata.stage);
        for (const R5SpirvDescriptor& descriptor : metadata.descriptors)
        {
            const auto existing = std::ranges::find_if(
                layout.descriptors,
                [&](const R5ProgramDescriptor& candidate)
                {
                    return candidate.descriptor.descriptor_set == descriptor.descriptor_set &&
                           candidate.descriptor.binding == descriptor.binding;
                });
            if (existing == layout.descriptors.end())
            {
                layout.descriptors.push_back({descriptor, stage_bit});
                continue;
            }
            if (!compatible(existing->descriptor, descriptor))
            {
                binding_diagnostic(diagnostics, "Conflicting SPIR-V resource layout at",
                                   descriptor.descriptor_set, descriptor.binding);
                return false;
            }
            existing->stages |= stage_bit;
        }

        for (const R5SpirvPushConstantRange& range : metadata.push_constants)
        {
            const auto existing =
                std::ranges::find_if(layout.push_constants,
                                     [&](const R5ProgramPushConstantRange& candidate)
                                     {
                                         return candidate.range.offset == range.offset &&
                                                candidate.range.size == range.size;
                                     });
            if (existing == layout.push_constants.end())
                layout.push_constants.push_back({range, stage_bit});
            else
                existing->stages |= stage_bit;
        }
    }

    std::ranges::sort(
        layout.descriptors, {}, [](const auto& descriptor)
        { return std::pair{descriptor.descriptor.descriptor_set, descriptor.descriptor.binding}; });

    for (const R5RequiredProgramResource& required : required_resources)
    {
        const auto existing = std::ranges::find_if(
            layout.descriptors,
            [&](const R5ProgramDescriptor& candidate)
            {
                return candidate.descriptor.descriptor_set == required.descriptor_set &&
                       candidate.descriptor.binding == required.binding;
            });
        if (existing == layout.descriptors.end())
        {
            binding_diagnostic(diagnostics, "Missing required SPIR-V resource at",
                               required.descriptor_set, required.binding);
            if (!required.semantic.empty())
            {
                diagnostics += " (";
                diagnostics += required.semantic;
                diagnostics += ')';
            }
            return false;
        }
        if (existing->descriptor.kind != required.kind)
        {
            binding_diagnostic(diagnostics,
                               "Required SPIR-V resource has the wrong descriptor kind at",
                               required.descriptor_set, required.binding);
            return false;
        }
        if (!required.shader_resource_name.empty() &&
            existing->descriptor.name != required.shader_resource_name)
        {
            binding_diagnostic(
                diagnostics, "Required SPIR-V resource has the wrong HLSL name at",
                required.descriptor_set, required.binding);
            diagnostics += "; expected ";
            diagnostics += required.shader_resource_name;
            diagnostics += ", reflected ";
            diagnostics += existing->descriptor.name;
            return false;
        }
    }
    return true;
}
} // namespace xray::render::r5
