#pragma once

#include "R5ShaderProgram.h"
#include "R5SpirvMetadata.h"

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
struct R5ShaderProgramArtifact
{
    std::vector<std::byte> spirv;
    R5SpirvMetadata metadata;
};

class R5ShaderProgramProvider
{
public:
    virtual ~R5ShaderProgramProvider() = default;
    virtual bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string& diagnostics) = 0;

    bool load_program(const R5ShaderProgramKey& program,
        R5ShaderProgramArtifact& artifact, std::string& diagnostics)
    {
        artifact = {};
        if (!load_spirv(program, artifact.spirv, diagnostics))
            return false;
        if (artifact.spirv.empty() ||
            artifact.spirv.size() % sizeof(std::uint32_t) != 0)
        {
            diagnostics = "Shader provider returned malformed SPIR-V";
            artifact = {};
            return false;
        }
        const auto* words =
            reinterpret_cast<const std::uint32_t*>(artifact.spirv.data());
        if (!reflect_r5_spirv(
                std::span{ words,
                    artifact.spirv.size() / sizeof(std::uint32_t) },
                artifact.metadata, diagnostics))
        {
            artifact = {};
            return false;
        }
        if (artifact.metadata.stage != program.stage ||
            artifact.metadata.entry_point != program.entry_point)
        {
            diagnostics =
                "SPIR-V entry point does not match the requested R5 program";
            artifact = {};
            return false;
        }
        return true;
    }

    bool load_program(std::string_view shader_name, R5ShaderStage stage,
        R5ShaderProgramArtifact& artifact, std::string& diagnostics)
    {
        R5ShaderProgramKey program;
        program.source_identity = shader_name;
        program.stage = stage;
        program.target_profile = r5_shader_stage_profile(stage);
        program.defines = r5_default_r4_shader_defines();
        return load_program(program, artifact, diagnostics);
    }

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
