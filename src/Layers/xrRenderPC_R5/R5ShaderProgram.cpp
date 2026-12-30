#include "R5ShaderProgram.h"
#include "ShaderCompiler.h"

#include <utility>

namespace xray::render::r5
{
namespace
{
std::wstring widen(std::string_view value)
{
    return { value.begin(), value.end() };
}
}

std::string_view r5_shader_stage_name(R5ShaderStage stage) noexcept
{
    switch (stage)
    {
    case R5ShaderStage::Vertex: return "vertex";
    case R5ShaderStage::TessellationControl: return "tessellation control";
    case R5ShaderStage::TessellationEvaluation: return "tessellation evaluation";
    case R5ShaderStage::Geometry: return "geometry";
    case R5ShaderStage::Fragment: return "fragment";
    case R5ShaderStage::Compute: return "compute";
    }
    return "unknown";
}

std::string_view r5_shader_stage_suffix(R5ShaderStage stage) noexcept
{
    switch (stage)
    {
    case R5ShaderStage::Vertex: return ".vs";
    case R5ShaderStage::TessellationControl: return ".hs";
    case R5ShaderStage::TessellationEvaluation: return ".ds";
    case R5ShaderStage::Geometry: return ".gs";
    case R5ShaderStage::Fragment: return ".ps";
    case R5ShaderStage::Compute: return ".cs";
    }
    return {};
}

std::string_view r5_shader_stage_profile(R5ShaderStage stage) noexcept
{
    switch (stage)
    {
    case R5ShaderStage::Vertex: return "vs_6_0";
    case R5ShaderStage::TessellationControl: return "hs_6_0";
    case R5ShaderStage::TessellationEvaluation: return "ds_6_0";
    case R5ShaderStage::Geometry: return "gs_6_0";
    case R5ShaderStage::Fragment: return "ps_6_0";
    case R5ShaderStage::Compute: return "cs_6_0";
    }
    return {};
}

std::vector<R5ShaderDefine> r5_default_r4_shader_defines()
{
    return {
        { "USE_DX11", "1" },
        { "SMAP_size", "2048" },
        { "FP16_FILTER", "1" },
        { "FP16_BLEND", "1" },
        { "USE_HWSMAP", "1" },
        { "USE_HWSMAP_PCF", "1" },
        { "USE_BRANCHING", "1" },
        { "USE_VTF", "1" },
        { "SKIN_NONE", "1" },
        { "SUN_SHAFTS_QUALITY", "2" },
        { "SSAO_QUALITY", "3" },
        { "SUN_QUALITY", "1" },
        { "SM_5", "1" },
    };
}

xray::shader::CompileRequest make_r5_shader_compile_request(
    const R5ShaderProgramKey& program, std::vector<std::byte> source)
{
    xray::shader::CompileRequest request;
    request.source_name = program.source_identity;
    request.source_name += r5_shader_stage_suffix(program.stage);
    request.source = std::move(source);

    std::string target_profile = program.target_profile.empty() ?
        std::string(r5_shader_stage_profile(program.stage)) : program.target_profile;
    // DXC has 16-bit types from HLSL 2018 and shader model 6.2 on.
    if (program.half_floats)
        target_profile.replace(target_profile.size() - 3, 3, "6_2");
    request.arguments = {
        L"-E",
        widen(program.entry_point),
        L"-T",
        widen(target_profile),
        L"-spirv",
        L"-fspv-target-env=vulkan1.3",
        L"-Zpr",
        L"-HV",
        program.half_floats ? L"2018" : L"2016",
    };
    if (program.half_floats)
        request.arguments.emplace_back(L"-enable-16bit-types");
    for (const R5ShaderDefine& define : program.defines)
    {
        std::string argument = define.name;
        if (!define.value.empty())
        {
            argument += '=';
            argument += define.value;
        }
        request.arguments.emplace_back(L"-D");
        request.arguments.emplace_back(widen(argument));
    }
    return request;
}
}
