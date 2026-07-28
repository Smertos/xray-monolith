#pragma once

#include "R5SpirvMetadata.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace xray::render::r5
{
using R5ShaderStageMask = std::uint32_t;

constexpr R5ShaderStageMask r5_shader_stage_bit(R5ShaderStage stage)
{
    return R5ShaderStageMask{1} << static_cast<unsigned>(stage);
}

struct R5ProgramDescriptor
{
    R5SpirvDescriptor descriptor;
    R5ShaderStageMask stages = 0;
};

struct R5ProgramPushConstantRange
{
    R5SpirvPushConstantRange range;
    R5ShaderStageMask stages = 0;
};

struct R5RequiredProgramResource
{
    std::uint32_t descriptor_set = 0;
    std::uint32_t binding = 0;
    R5SpirvDescriptorKind kind = R5SpirvDescriptorKind::Sampler;
    std::string semantic;
    std::string shader_resource_name;
};

struct R5ProgramLayout
{
    std::vector<R5ProgramDescriptor> descriptors;
    std::vector<R5ProgramPushConstantRange> push_constants;
};

bool build_r5_program_layout(std::span<const R5SpirvMetadata> stages,
                             std::span<const R5RequiredProgramResource> required_resources,
                             R5ProgramLayout& layout, std::string& diagnostics);
} // namespace xray::render::r5
