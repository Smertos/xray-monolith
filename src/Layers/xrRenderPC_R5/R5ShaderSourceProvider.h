#pragma once

#include "R5ShaderProgramProvider.h"
#include "ShaderCompiler.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
using R5ShaderReadCallback =
    bool (*)(void* context, std::string_view path, std::vector<std::byte>& bytes);

class R5ShaderSourceProvider final : public xray::shader::IncludeResolver
{
public:
    R5ShaderSourceProvider(R5ShaderReadCallback read, void* context) noexcept;

    bool load_stage(std::string_view shader_name, R5ShaderStage stage,
        std::vector<std::byte>& bytes);
    bool load(std::string_view identity, std::vector<std::byte>& bytes) override;

    const std::vector<std::string>& last_attempts() const noexcept;

private:
    bool try_path(std::string path, std::vector<std::byte>& bytes);

    R5ShaderReadCallback read_ = nullptr;
    void* context_ = nullptr;
    std::vector<std::string> last_attempts_;
};
}
