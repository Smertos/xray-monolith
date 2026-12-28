#pragma once

#ifndef XR_MODULES
#include "R5ShaderCache.h"
#include "R5ShaderCacheDirectory.h"
#include "R5ShaderProgramProvider.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"
#endif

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
    R5ShaderCache& cache() noexcept { return cache_; }
    R5ShaderCacheStorage& cache_storage() noexcept { return storage_; }
    using R5ShaderProgramProvider::load_spirv;
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string& diagnostics) override;

private:
    static bool read_shader(void* context, std::string_view path,
        std::vector<std::byte>& bytes);

    R5ShaderCacheDirectory storage_;
    xray::shader::DxcCompiler compiler_;
    R5ShaderSourceProvider source_provider_;
    R5ShaderCache cache_;
};
}
