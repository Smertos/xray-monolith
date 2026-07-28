#pragma once

#include "R5ShaderProgram.h"
#include "R5ShaderProgramProvider.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
struct R5LightingShaderRecipe
{
    std::string_view identity;
    std::string_view vertex_source;
    std::string_view fragment_source;
    std::string_view tessellation_control_source;
    std::string_view tessellation_evaluation_source;
    bool per_sample = false;
    bool per_skin = false;
};

struct R5LightingShaderCensusEntry
{
    R5ShaderProgramKey program;
    bool compiled = false;
    R5SpirvMetadata metadata;
    std::string diagnostics;
};

std::span<const R5LightingShaderRecipe> r5_lighting_shader_recipes() noexcept;
std::vector<R5ShaderProgramKey> r5_lighting_shader_programs();
std::vector<R5LightingShaderCensusEntry> run_r5_lighting_shader_census(
    R5ShaderProgramProvider& provider);
}
