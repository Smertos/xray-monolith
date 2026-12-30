#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xray::shader
{
struct CompileRequest;
}

namespace xray::render::r5
{
enum class R5ShaderStage
{
    Vertex,
    TessellationControl,
    TessellationEvaluation,
    Geometry,
    Fragment,
    Compute,
};

struct R5ShaderDefine
{
    std::string name;
    std::string value;

    bool operator==(const R5ShaderDefine&) const = default;
};

struct R5ShaderProgramKey
{
    std::string source_identity;
    R5ShaderStage stage = R5ShaderStage::Vertex;
    std::string entry_point = "main";
    std::string target_profile;
    std::vector<R5ShaderDefine> defines;
    std::string recipe_identity;
    // "half" has 16 bits, which needs the device feature shaderFloat16. Otherwise it is
    // another name of float.
    bool half_floats = false;
};

std::string_view r5_shader_stage_name(R5ShaderStage stage) noexcept;
std::string_view r5_shader_stage_suffix(R5ShaderStage stage) noexcept;
std::string_view r5_shader_stage_profile(R5ShaderStage stage) noexcept;
std::vector<R5ShaderDefine> r5_default_r4_shader_defines();

xray::shader::CompileRequest make_r5_shader_compile_request(
    const R5ShaderProgramKey& program, std::vector<std::byte> source);
}
