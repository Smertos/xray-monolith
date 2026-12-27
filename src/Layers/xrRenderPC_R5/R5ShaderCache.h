#pragma once

#include "R5ShaderProgram.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
// FNV-1a. Protects cache files against damage and accidental collisions.
std::uint64_t r5_cache_hash(std::span<const std::byte> data) noexcept;

struct R5ShaderCacheKey
{
    std::string storage_identity;
    // Of everything that the compiler gets except the includes.
    std::uint64_t configuration_size = 0;
    std::uint64_t configuration_hash = 0;
};

enum class R5ShaderCacheLookup
{
    Miss,
    Hit,
};

class R5ShaderCacheStorage
{
public:
    virtual ~R5ShaderCacheStorage() = default;
    virtual bool read(std::string_view identity, std::vector<std::byte>& bytes) = 0;
    virtual bool replace(std::string_view identity, const std::vector<std::byte>& bytes) = 0;
};

class R5ShaderCache final
{
public:
    explicit R5ShaderCache(R5ShaderCacheStorage& storage) noexcept;

    R5ShaderCacheKey key(std::string_view shader_name, R5ShaderStage stage,
        const xray::shader::CompileRequest& request,
        std::string_view compiler_identity) const;
    R5ShaderCacheKey key(const R5ShaderProgramKey& program,
        const xray::shader::CompileRequest& request,
        std::string_view compiler_identity) const;

    R5ShaderCacheLookup restore(const R5ShaderCacheKey& key,
        xray::shader::IncludeResolver& resolver, std::vector<std::byte>& spirv) const;
    bool save(const R5ShaderCacheKey& key,
        const std::vector<xray::shader::SourceDependency>& dependencies,
        const std::vector<std::byte>& spirv) const;

private:
    R5ShaderCacheStorage* storage_ = nullptr;
};
}
