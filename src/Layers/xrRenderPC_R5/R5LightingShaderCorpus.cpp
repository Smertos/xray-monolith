#ifdef XR_MODULES
#include <locale.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5LightingShaderCorpus.h"
#endif

#include <algorithm>
#include <array>
#include <string>

namespace xray::render::r5
{
namespace
{
constexpr R5LightingShaderRecipe Recipes[] = {
    // Shadow producers selected by R4 deferred blenders.
    { "shadow.static", "shadow_direct_base", "dumb" },
    { "shadow.static_aref", "shadow_direct_base_aref", "shadow_direct_base_aref" },
    { "shadow.model", "shadow_direct_model", "dumb", {}, {}, false, true },
    { "shadow.model_aref", "shadow_direct_model_aref", "shadow_direct_base_aref", {}, {}, false, true },
    { "shadow.tree_wind", "shadow_direct_tree", "dumb" },
    { "shadow.tree_static", "shadow_direct_tree_s", "dumb" },
    { "shadow.tree_wind_aref", "shadow_direct_tree_aref", "shadow_direct_base_aref" },
    { "shadow.tree_static_aref", "shadow_direct_tree_s_aref", "shadow_direct_base_aref" },
    { "shadow.tessellated", "deffer_base_bump", "dumb", "DX11/tess", "DX11/tess_shadow" },
    { "shadow.minmax", "stub_notransform_2uv", "create_minmax_sm" },

    // Stencil and accumulator masks.
    { "mask.point", "accum_mask", "dumb" },
    { "mask.spot", "accum_mask", "dumb" },
    { "mask.sun.nomsaa", "stub_notransform_t", "accum_sun_mask_nomsaa" },
    { "mask.volume.nomsaa", "accum_volume", "copy_p_nomsaa" },
    { "mask.copy.nomsaa", "stub_notransform_t", "copy_nomsaa" },
    { "mask.sun.msaa", "stub_notransform_t", "accum_sun_mask_msaa", {}, {}, true },
    { "mask.volume.msaa", "accum_volume", "copy_p_msaa", {}, {}, true },
    { "mask.copy.msaa", "stub_notransform_t", "copy_msaa", {}, {}, true },

    // Directional sun accumulation.
    { "sun.near.nomsaa", "accum_sun", "accum_sun_near_nomsaa_nominmax" },
    { "sun.far.nomsaa", "accum_sun", "accum_sun_far_nomsaa" },
    { "sun.luminance.nomsaa", "stub_notransform_aa_AA", "accum_sun_nomsaa" },
    { "sun.near_minmax.nomsaa", "accum_sun", "accum_sun_near_nomsaa_minmax" },
    { "sun.near.msaa", "accum_sun", "accum_sun_near_msaa_nominmax", {}, {}, true },
    { "sun.far.msaa", "accum_sun", "accum_sun_far_msaa", {}, {}, true },
    { "sun.luminance.msaa", "stub_notransform_aa_AA", "accum_sun_msaa", {}, {}, true },
    { "sun.near_minmax.msaa", "accum_sun", "accum_sun_near_msaa_minmax", {}, {}, true },

    // Local and reflected lighting.
    { "local.point.unshadowed.nomsaa", "accum_volume", "accum_omni_unshadowed_nomsaa" },
    { "local.point.normal.nomsaa", "accum_volume", "accum_omni_normal_nomsaa" },
    { "local.point.translucent.nomsaa", "accum_volume", "accum_omni_transluent_nomsaa" },
    { "local.point.unshadowed.msaa", "accum_volume", "accum_omni_unshadowed_msaa", {}, {}, true },
    { "local.point.normal.msaa", "accum_volume", "accum_omni_normal_msaa", {}, {}, true },
    { "local.point.translucent.msaa", "accum_volume", "accum_omni_transluent_msaa", {}, {}, true },
    { "local.spot.unshadowed.nomsaa", "accum_volume", "accum_spot_unshadowed_nomsaa" },
    { "local.spot.normal.nomsaa", "accum_volume", "accum_spot_normal_nomsaa" },
    { "local.spot.fullsize.nomsaa", "accum_volume", "accum_spot_fullsize_nomsaa" },
    { "local.spot.unshadowed.msaa", "accum_volume", "accum_spot_unshadowed_msaa", {}, {}, true },
    { "local.spot.normal.msaa", "accum_volume", "accum_spot_normal_msaa", {}, {}, true },
    { "local.spot.fullsize.msaa", "accum_volume", "accum_spot_fullsize_msaa", {}, {}, true },
    { "local.reflected.nomsaa", "accum_volume", "accum_indirect_nomsaa" },
    { "local.reflected.msaa", "accum_volume", "accum_indirect_msaa", {}, {}, true },

    // Scripted R4 self-light special elements, rendered after direct sun.
    { "emissive.model.constant", "shadow_direct_model", "accum_emissive", {}, {}, false, true },
    { "emissive.model.pda", "shadow_direct_model", "accum_emissive_det", {}, {}, false, true },
    { "emissive.model.luma", "shadow_direct_model", "accum_emissivel", {}, {}, false, true },

    // Volumetric contributions.
    { "volumetric.local.nomsaa", "accum_volumetric", "accum_volumetric" },
    { "volumetric.local.msaa", "accum_volumetric", "accum_volumetric_msaa", {}, {}, true },
    { "volumetric.sun.nomsaa", "accum_volumetric_sun_nomsaa", "accum_volumetric_sun_nomsaa" },
    { "volumetric.sun_minmax.nomsaa", "accum_volumetric_sun_nomsaa_minmax", "accum_volumetric_sun_nomsaa_minmax" },
    { "volumetric.sun.msaa", "accum_sun", "accum_volumetric_sun_msaa", {}, {}, true },
    { "volumetric.sunshafts.mask", "ssss_notransform", "ogse_sunshafts_mask" },
    { "volumetric.sunshafts.blur", "ssss_notransform", "ogse_sunshafts_blur" },
    { "volumetric.sunshafts.final", "ssss_notransform", "ogse_sunshafts_final" },

    // Exposure and required lighting composition.
    { "luminance.initial", "stub_notransform_build", "bloom_luminance_1" },
    { "luminance.downsample", "stub_notransform_filter", "bloom_luminance_2" },
    { "luminance.adapt", "stub_notransform_filter", "bloom_luminance_3" },
    { "combine.lighting.nomsaa", "combine_1", "combine_1_nomsaa" },
    { "combine.lighting.msaa", "combine_1", "combine_1_msaa", {}, {}, true },
    { "combine.volumetric", "combine_volumetric", "combine_volumetric" },
    { "combine.aa", "stub_notransform_aa_AA", "combine_2_AA" },
    { "combine.no_aa", "stub_notransform_aa_AA", "combine_2_NAA" },
    { "combine.aa_distort", "stub_notransform_aa_AA", "combine_2_AA_D" },
    { "combine.no_aa_distort", "stub_notransform_aa_AA", "combine_2_NAA_D" },

    // Light-volume occlusion query geometry.
    { "occlusion.volume", "dumb", "dumb" },
    { "occlusion.screen", "stub_notransform_t", "dumb" },
};

void add_program(std::vector<R5ShaderProgramKey>& programs,
    std::string_view recipe_identity, std::string_view source,
    R5ShaderStage stage, const std::vector<R5ShaderDefine>& defines)
{
    if (source.empty())
        return;
    R5ShaderProgramKey program;
    program.source_identity = source;
    program.stage = stage;
    program.target_profile = r5_shader_stage_profile(stage);
    program.defines = defines;
    program.recipe_identity = recipe_identity;
    programs.push_back(std::move(program));
}

void add_recipe(std::vector<R5ShaderProgramKey>& programs,
    const R5LightingShaderRecipe& recipe, std::string identity,
    std::vector<R5ShaderDefine> defines)
{
    add_program(programs, identity, recipe.vertex_source,
        R5ShaderStage::Vertex, defines);
    add_program(programs, identity, recipe.tessellation_control_source,
        R5ShaderStage::TessellationControl, defines);
    add_program(programs, identity, recipe.tessellation_evaluation_source,
        R5ShaderStage::TessellationEvaluation, defines);
    add_program(programs, identity, recipe.fragment_source,
        R5ShaderStage::Fragment, defines);
}
}

std::span<const R5LightingShaderRecipe> r5_lighting_shader_recipes() noexcept
{
    return Recipes;
}

std::vector<R5ShaderProgramKey> r5_lighting_shader_programs()
{
    std::vector<R5ShaderProgramKey> programs;
    for (const R5LightingShaderRecipe& recipe : Recipes)
    {
        if (recipe.per_skin)
        {
            for (int skin = -1; skin != 5; ++skin)
            {
                std::string identity(recipe.identity);
                identity += "/skin-";
                identity += skin < 0 ? "none" : std::to_string(skin);
                std::vector<R5ShaderDefine> defines =
                    r5_default_r4_shader_defines();
                std::erase_if(defines, [](const R5ShaderDefine& define)
                {
                    return define.name.starts_with("SKIN_");
                });
                defines.push_back({
                    skin < 0 ? "SKIN_NONE" : "SKIN_" + std::to_string(skin),
                    "1",
                });
                add_recipe(programs, recipe, std::move(identity),
                    std::move(defines));
            }
            continue;
        }

        if (!recipe.per_sample)
        {
            add_recipe(programs, recipe, std::string(recipe.identity),
                r5_default_r4_shader_defines());
            continue;
        }

        for (unsigned sample = 0; sample != 8; ++sample)
        {
            std::string identity(recipe.identity);
            identity += "/sample-";
            identity += static_cast<char>('0' + sample);
            std::vector<R5ShaderDefine> defines =
                r5_default_r4_shader_defines();
            defines.push_back({ "ISAMPLE", std::to_string(sample) });
            add_recipe(
                programs, recipe, std::move(identity), std::move(defines));
        }
    }
    return programs;
}

std::vector<R5LightingShaderCensusEntry> run_r5_lighting_shader_census(
    R5ShaderProgramProvider& provider)
{
    std::vector<R5LightingShaderCensusEntry> results;
    for (R5ShaderProgramKey& program : r5_lighting_shader_programs())
    {
        R5LightingShaderCensusEntry result;
        result.program = std::move(program);
        R5ShaderProgramArtifact artifact;
        result.compiled = provider.load_program(
            result.program, artifact, result.diagnostics);
        result.metadata = std::move(artifact.metadata);
        results.push_back(std::move(result));
    }
    return results;
}
}
