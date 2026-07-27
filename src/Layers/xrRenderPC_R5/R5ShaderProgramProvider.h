#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
enum class R5ShaderStage
{
    Vertex,
    Fragment,
};

class R5ShaderProgramProvider
{
public:
    virtual ~R5ShaderProgramProvider() = default;
    virtual bool load_spirv(std::string_view shader_name, R5ShaderStage stage,
        std::vector<std::byte>& spirv, std::string& diagnostics) = 0;
};
}
