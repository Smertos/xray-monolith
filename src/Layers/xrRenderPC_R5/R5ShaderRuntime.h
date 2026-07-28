#pragma once

#include "R5ShaderCache.h"
#include "R5ShaderProgramProvider.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#include <memory>

namespace xray::render::r5
{
class R5ShaderRuntime final : public R5ShaderProgramProvider
{
public:
    R5ShaderRuntime();
    ~R5ShaderRuntime() override;

    R5ShaderRuntime(const R5ShaderRuntime&) = delete;
    R5ShaderRuntime& operator=(const R5ShaderRuntime&) = delete;

    bool available() const noexcept;
    using R5ShaderProgramProvider::load_spirv;
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string& diagnostics) override;

private:
    class Storage;

    static bool read_shader(void* context, std::string_view path,
        std::vector<std::byte>& bytes);

    std::unique_ptr<Storage> storage_;
    xray::shader::DxcCompiler compiler_;
    R5ShaderSourceProvider source_provider_;
    std::unique_ptr<R5ShaderCache> cache_;
};
}
