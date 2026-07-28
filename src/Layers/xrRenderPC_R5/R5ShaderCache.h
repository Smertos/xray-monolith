#pragma once

#include "R5ShaderProgram.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
using R5ShaderCrc32 =
    std::uint32_t (*)(const void* data, std::uint32_t size, std::uint32_t initial);

struct R5ShaderCacheKey
{
    std::string storage_identity;
    std::uint32_t configuration_crc = 0;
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
    R5ShaderCache(R5ShaderCacheStorage& storage, R5ShaderCrc32 crc32) noexcept;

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
    std::uint32_t crc(const void* data, std::size_t size,
        std::uint32_t initial = 0) const;

    R5ShaderCacheStorage* storage_ = nullptr;
    R5ShaderCrc32 crc32_ = nullptr;
};
}
