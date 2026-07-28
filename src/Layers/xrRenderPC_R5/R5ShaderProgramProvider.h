#pragma once

#include "R5ShaderProgram.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
class R5ShaderProgramProvider
{
public:
    virtual ~R5ShaderProgramProvider() = default;
    virtual bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string& diagnostics) = 0;

    bool load_spirv(std::string_view shader_name, R5ShaderStage stage,
        std::vector<std::byte>& spirv, std::string& diagnostics)
    {
        R5ShaderProgramKey program;
        program.source_identity = shader_name;
        program.stage = stage;
        program.target_profile = r5_shader_stage_profile(stage);
        program.defines = r5_default_r4_shader_defines();
        return load_spirv(program, spirv, diagnostics);
    }
};
}
