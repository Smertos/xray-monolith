#ifdef XR_MODULES
#include "xrPrelude.h"
#include "macros/vulkan.h"
import std.compat;
import xr.r5.pure;
#endif
#ifndef XR_MODULES
#include "R5FrameRecipe.h"
#endif

#include <array>
#include <optional>
#include <unordered_set>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t ResourceCount = static_cast<std::size_t>(R5FrameResource::Count);

struct ResourceState
{
    bool produced = false;
    bool consumed_since_write = true;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stage_mask = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access_mask = VK_ACCESS_2_NONE;
};

std::size_t resource_index(R5FrameResource resource)
{
    return static_cast<std::size_t>(resource);
}

bool reads(R5FrameAccess access)
{
    return access != R5FrameAccess::Write;
}

bool writes(R5FrameAccess access)
{
    return access != R5FrameAccess::Read;
}

bool valid_layout(const R5FrameResourceUse& use, R5FramePassKind kind)
{
    if (kind == R5FramePassKind::Present)
    {
        return use.access == R5FrameAccess::Read && use.layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    }
    if (use.layout == VK_IMAGE_LAYOUT_UNDEFINED || use.layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR)
    {
        return false;
    }
    if (use.access == R5FrameAccess::Read)
    {
        return use.layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL ||
               use.layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL ||
               use.layout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ||
               use.layout == VK_IMAGE_LAYOUT_GENERAL;
    }
    if (use.access == R5FrameAccess::ReadWrite)
    {
        return use.layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL ||
               use.layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
               use.layout == VK_IMAGE_LAYOUT_GENERAL;
    }
    return use.layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL ||
           use.layout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL ||
           use.layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ||
           use.layout == VK_IMAGE_LAYOUT_GENERAL;
}

void use_diagnostic(std::string& diagnostics, const R5FramePass& pass, R5FrameResource resource,
                    const char* reason)
{
    diagnostics = "Frame pass ";
    diagnostics += pass.name;
    diagnostics += " uses ";
    diagnostics += r5_frame_resource_name(resource);
    diagnostics += ": ";
    diagnostics += reason;
}
} // namespace

const char* r5_frame_resource_name(R5FrameResource resource) noexcept
{
    switch (resource)
    {
    case R5FrameResource::DepthCoverage:
        return "depth/coverage";
    case R5FrameResource::PositionNormalMaterial:
        return "position/normal/material";
    case R5FrameResource::AlbedoGloss:
        return "albedo/gloss";
    case R5FrameResource::LightAccumulator:
        return "FP16 light accumulator";
    case R5FrameResource::VolumetricContribution:
        return "volumetric contribution";
    case R5FrameResource::SceneColor:
        return "scene color";
    case R5FrameResource::LuminancePyramid:
        return "luminance pyramid";
    case R5FrameResource::LuminanceHistory:
        return "luminance history";
    case R5FrameResource::FinalSdr:
        return "final SDR output";
    case R5FrameResource::Count:
        break;
    }
    return "invalid frame resource";
}

const R5FrameResourceDeclaration* find_r5_frame_resource(const R5FrameRecipe& recipe,
                                                         R5FrameResource resource) noexcept
{
    for (const R5FrameResourceDeclaration& declaration : recipe.resources)
    {
        if (declaration.semantic == resource)
            return &declaration;
    }
    return nullptr;
}

R5FrameRecipe r5_unlit_frame_recipe()
{
    R5FrameRecipe recipe;
    recipe.resources = {
        {R5FrameResource::DepthCoverage, R5FrameResourceLifetime::Extent, VK_IMAGE_LAYOUT_UNDEFINED,
         VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
        {R5FrameResource::PositionNormalMaterial, R5FrameResourceLifetime::Extent,
         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {R5FrameResource::AlbedoGloss, R5FrameResourceLifetime::Extent,
         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {R5FrameResource::LightAccumulator,
         R5FrameResourceLifetime::Extent,
         VK_IMAGE_LAYOUT_UNDEFINED,
         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {R5FrameResource::VolumetricContribution},
        {R5FrameResource::SceneColor, R5FrameResourceLifetime::Extent,
         VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {R5FrameResource::LuminancePyramid},
        {R5FrameResource::LuminanceHistory, R5FrameResourceLifetime::History,
         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {R5FrameResource::FinalSdr, R5FrameResourceLifetime::Extent, VK_IMAGE_LAYOUT_UNDEFINED,
         VK_IMAGE_LAYOUT_PRESENT_SRC_KHR},
    };

    const auto color_write = [](R5FrameResource resource)
    {
        return R5FrameResourceUse{
            .resource = resource,
            .access = R5FrameAccess::Write,
            .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            .access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        };
    };
    recipe.passes = {
        {
            .name = "deferred-surface",
            .uses =
                {
                    {
                        .resource = R5FrameResource::DepthCoverage,
                        .access = R5FrameAccess::Write,
                        .layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                      VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        .access_mask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    },
                    color_write(R5FrameResource::PositionNormalMaterial),
                    color_write(R5FrameResource::AlbedoGloss),
                },
        },
        {
            .name = "light-accumulation",
            .uses =
                {
                    {
                        .resource =
                            R5FrameResource::PositionNormalMaterial,
                        .access = R5FrameAccess::Read,
                        .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        .access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    },
                    {
                        .resource = R5FrameResource::AlbedoGloss,
                        .access = R5FrameAccess::Read,
                        .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        .access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    },
                    color_write(R5FrameResource::LightAccumulator),
                },
        },
        {
            .name = "surface-preview",
            .uses =
                {
                    {
                        .resource = R5FrameResource::AlbedoGloss,
                        .access = R5FrameAccess::Read,
                        .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        .access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    },
                    color_write(R5FrameResource::SceneColor),
                },
        },
        {
            .name = "forward-overlay",
            .uses =
                {
                    {
                        .resource = R5FrameResource::DepthCoverage,
                        .access = R5FrameAccess::ReadWrite,
                        .layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                      VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        .access_mask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                       VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    },
                    {
                        .resource = R5FrameResource::SceneColor,
                        .access = R5FrameAccess::ReadWrite,
                        .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        .access_mask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    },
                },
        },
        {
            .name = "post-combine-naa",
            .dynamic_rendering = true,
            .uses =
                {
                    {
                        .resource = R5FrameResource::SceneColor,
                        .access = R5FrameAccess::Read,
                        .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        .stage_mask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        .access_mask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    },
                    color_write(R5FrameResource::FinalSdr),
                },
        },
        {
            .name = "present",
            .kind = R5FramePassKind::Present,
            .uses =
                {
                    {
                        .resource = R5FrameResource::FinalSdr,
                        .access = R5FrameAccess::Read,
                        .layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                    },
                },
        },
    };
    return recipe;
}

bool compile_r5_frame_recipe(const R5FrameRecipe& recipe, R5CompiledFrameRecipe& compiled,
                             std::string& diagnostics)
{
    compiled = {};
    diagnostics.clear();

    std::array<std::optional<R5FrameResourceDeclaration>, ResourceCount> declarations;
    for (const R5FrameResourceDeclaration& declaration : recipe.resources)
    {
        const std::size_t index = resource_index(declaration.semantic);
        if (index >= declarations.size() || declarations[index])
        {
            diagnostics = "Frame recipe has a duplicate or invalid resource declaration";
            return false;
        }
        declarations[index] = declaration;
    }

    std::array<ResourceState, ResourceCount> current_states;
    std::array<ResourceState, ResourceCount> previous_history_states;
    for (std::size_t index = 0; index != declarations.size(); ++index)
    {
        if (!declarations[index])
            continue;
        ResourceState& current = current_states[index];
        current.produced = declarations[index]->externally_produced;
        current.layout = declarations[index]->initial_layout;
        if (declarations[index]->lifetime == R5FrameResourceLifetime::History)
        {
            ResourceState& previous = previous_history_states[index];
            previous.produced = true;
            previous.layout = declarations[index]->initial_layout;
        }
    }

    std::unordered_set<std::string> pass_names;
    for (const R5FramePass& pass : recipe.passes)
    {
        if (pass.name.empty() || !pass_names.emplace(pass.name).second)
        {
            diagnostics = "Frame recipe has an empty or duplicate pass name";
            return false;
        }
        R5CompiledFramePass compiled_pass{
            .name = pass.name,
            .kind = pass.kind,
            .dynamic_rendering = pass.dynamic_rendering,
        };
        std::array<bool, ResourceCount> used_in_pass = {};
        for (const R5FrameResourceUse& use : pass.uses)
        {
            const std::size_t index = resource_index(use.resource);
            if (index >= declarations.size() || !declarations[index])
            {
                use_diagnostic(diagnostics, pass, use.resource, "resource is undeclared");
                return false;
            }
            if (used_in_pass[index])
            {
                use_diagnostic(diagnostics, pass, use.resource,
                               "resource is used more than once in the pass");
                return false;
            }
            used_in_pass[index] = true;

            const R5FrameResourceDeclaration& declaration = *declarations[index];
            if (declaration.lifetime == R5FrameResourceLifetime::History)
            {
                const bool valid_history = (use.access == R5FrameAccess::Read &&
                                            use.history == R5FrameHistoryRole::Previous) ||
                                           (use.access == R5FrameAccess::Write &&
                                            use.history == R5FrameHistoryRole::Current);
                if (!valid_history)
                {
                    use_diagnostic(diagnostics, pass, use.resource,
                                   "invalid history role or access");
                    return false;
                }
            }
            else if (use.history != R5FrameHistoryRole::None)
            {
                use_diagnostic(diagnostics, pass, use.resource,
                               "non-history resource has a history role");
                return false;
            }
            if (!valid_layout(use, pass.kind))
            {
                use_diagnostic(diagnostics, pass, use.resource, "invalid layout");
                return false;
            }
            if (pass.kind != R5FramePassKind::Present &&
                (use.stage_mask == VK_PIPELINE_STAGE_2_NONE || use.access_mask == VK_ACCESS_2_NONE))
            {
                use_diagnostic(diagnostics, pass, use.resource, "stage or access mask is empty");
                return false;
            }

            ResourceState& state = use.history == R5FrameHistoryRole::Previous
                                       ? previous_history_states[index]
                                       : current_states[index];
            if (reads(use.access) && !state.produced)
            {
                use_diagnostic(diagnostics, pass, use.resource, "resource has no producer");
                return false;
            }
            if (use.access == R5FrameAccess::Write && state.produced &&
                !state.consumed_since_write && !use.discard_previous)
            {
                use_diagnostic(diagnostics, pass, use.resource,
                               "write-after-write hazard requires an explicit discard");
                return false;
            }

            if (state.layout != use.layout || state.access_mask != use.access_mask ||
                state.stage_mask != use.stage_mask)
            {
                compiled_pass.barriers.push_back({
                    .resource = use.resource,
                    .history = use.history,
                    .source_stage_mask = state.stage_mask,
                    .source_access_mask = state.access_mask,
                    .destination_stage_mask = use.stage_mask,
                    .destination_access_mask = use.access_mask,
                    .old_layout = state.layout,
                    .new_layout = use.layout,
                });
            }
            if (reads(use.access))
                state.consumed_since_write = true;
            if (writes(use.access))
            {
                state.produced = true;
                state.consumed_since_write = false;
            }
            state.layout = use.layout;
            state.stage_mask = use.stage_mask;
            state.access_mask = use.access_mask;
        }
        compiled.passes.push_back(std::move(compiled_pass));
    }

    for (std::size_t index = 0; index != declarations.size(); ++index)
    {
        if (!declarations[index] || declarations[index]->final_layout == VK_IMAGE_LAYOUT_UNDEFINED)
        {
            continue;
        }
        const ResourceState& state = current_states[index];
        if (!state.produced)
            continue;
        if (state.layout != declarations[index]->final_layout)
        {
            compiled.final_barriers.push_back({
                .resource = declarations[index]->semantic,
                .source_stage_mask = state.stage_mask,
                .source_access_mask = state.access_mask,
                .old_layout = state.layout,
                .new_layout = declarations[index]->final_layout,
            });
        }
    }
    return true;
}
} // namespace xray::render::r5
