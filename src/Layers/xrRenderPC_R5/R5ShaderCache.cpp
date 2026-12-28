#ifdef XR_MODULES
#include <locale.h>
#include <string.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure2;
#endif
#ifndef XR_MODULES
#include "R5ShaderCache.h"
#endif

#include <cstring>
#include <limits>

namespace xray::render::r5
{
namespace
{
constexpr std::uint32_t CacheMagic = 0x43533552u;
constexpr std::uint32_t CacheSchema = 2;
constexpr std::uint32_t CachedSpirvMagic = 0x07230203u;
constexpr std::uint32_t MaximumDependencyCount = 4096;

void append_u32(std::vector<std::byte>& bytes, std::uint32_t value)
{
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
}

void append_u64(std::vector<std::byte>& bytes, std::uint64_t value)
{
    for (unsigned shift = 0; shift < 64; shift += 8)
        bytes.push_back(static_cast<std::byte>((value >> shift) & 0xffu));
}

void append_data(std::vector<std::byte>& bytes, const void* data, std::size_t size)
{
    if (size == 0)
        return;
    const auto* begin = static_cast<const std::byte*>(data);
    bytes.insert(bytes.end(), begin, begin + size);
}

void append_string(std::vector<std::byte>& bytes, std::string_view value)
{
    append_u32(bytes, static_cast<std::uint32_t>(value.size()));
    append_data(bytes, value.data(), value.size());
}

class Cursor
{
public:
    explicit Cursor(const std::vector<std::byte>& bytes) noexcept
        : cursor_(bytes.data()), remaining_(bytes.size())
    {
    }

    bool read_u32(std::uint32_t& value)
    {
        if (remaining_ < 4)
            return false;
        value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8)
            value |= std::to_integer<std::uint32_t>(*cursor_++) << shift;
        remaining_ -= 4;
        return true;
    }

    bool read_u64(std::uint64_t& value)
    {
        if (remaining_ < 8)
            return false;
        value = 0;
        for (unsigned shift = 0; shift < 64; shift += 8)
            value |= std::to_integer<std::uint64_t>(*cursor_++) << shift;
        remaining_ -= 8;
        return true;
    }

    bool read_string(std::string& value)
    {
        std::uint32_t size = 0;
        if (!read_u32(size) || size > remaining_)
            return false;
        value.assign(reinterpret_cast<const char*>(cursor_), size);
        cursor_ += size;
        remaining_ -= size;
        return true;
    }

    bool read_bytes(std::size_t size, std::vector<std::byte>& value)
    {
        if (size > remaining_)
            return false;
        value.assign(cursor_, cursor_ + size);
        cursor_ += size;
        remaining_ -= size;
        return true;
    }

    std::size_t remaining() const noexcept { return remaining_; }

private:
    const std::byte* cursor_ = nullptr;
    std::size_t remaining_ = 0;
};

bool has_spirv_magic(const std::vector<std::byte>& bytes)
{
    if (bytes.size() < sizeof(CachedSpirvMagic))
        return false;
    std::uint32_t magic = 0;
    std::memcpy(&magic, bytes.data(), sizeof(magic));
    return magic == CachedSpirvMagic;
}

std::string narrow_argument(const std::wstring& argument)
{
    std::string result;
    result.reserve(argument.size());
    for (wchar_t character : argument)
        result.push_back(character <= 0x7f ? static_cast<char>(character) : '?');
    return result;
}

std::string hexadecimal(std::uint64_t value)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(16, '0');
    for (std::size_t index = result.size(); index-- > 0;)
    {
        result[index] = digits[value & 0xfu];
        value >>= 4u;
    }
    return result;
}
}

std::uint64_t r5_cache_hash(std::span<const std::byte> data) noexcept
{
    std::uint64_t hash = 0xcbf29ce484222325u;
    for (const std::byte value : data)
        hash = (hash ^ std::to_integer<std::uint64_t>(value)) * 0x100000001b3u;
    return hash;
}

R5ShaderCache::R5ShaderCache(R5ShaderCacheStorage& storage) noexcept
    : storage_(&storage)
{
}

R5ShaderCacheKey R5ShaderCache::key(std::string_view shader_name,
    R5ShaderStage stage, const xray::shader::CompileRequest& request,
    std::string_view compiler_identity) const
{
    R5ShaderProgramKey program;
    program.source_identity = shader_name;
    program.stage = stage;
    return key(program, request, compiler_identity);
}

R5ShaderCacheKey R5ShaderCache::key(const R5ShaderProgramKey& program,
    const xray::shader::CompileRequest& request,
    std::string_view compiler_identity) const
{
    std::vector<std::byte> framed;
    append_u32(framed, CacheSchema);
    append_string(framed, program.source_identity);
    append_u32(framed, static_cast<std::uint32_t>(program.stage));
    append_string(framed, program.entry_point);
    append_string(framed, program.target_profile);
    append_u32(framed, static_cast<std::uint32_t>(program.defines.size()));
    for (const R5ShaderDefine& define : program.defines)
    {
        append_string(framed, define.name);
        append_string(framed, define.value);
    }
    append_string(framed, program.recipe_identity);
    append_string(framed, request.source_name);
    append_u64(framed, request.source.size());
    append_data(framed, request.source.data(), request.source.size());
    append_u32(framed, static_cast<std::uint32_t>(request.arguments.size()));
    for (const std::wstring& argument : request.arguments)
        append_string(framed, narrow_argument(argument));
    append_string(framed, compiler_identity);

    R5ShaderCacheKey result;
    result.configuration_size = framed.size();
    result.configuration_hash = r5_cache_hash(framed);
    result.storage_identity = program.source_identity;
    result.storage_identity += r5_shader_stage_suffix(program.stage);
    result.storage_identity += '.';
    result.storage_identity += hexadecimal(result.configuration_hash);
    return result;
}

R5ShaderCacheLookup R5ShaderCache::restore(const R5ShaderCacheKey& key,
    xray::shader::IncludeResolver& resolver, std::vector<std::byte>& spirv) const
{
    spirv.clear();
    std::vector<std::byte> encoded;
    if (!storage_ || !storage_->read(key.storage_identity, encoded))
        return R5ShaderCacheLookup::Miss;

    Cursor cursor(encoded);
    std::uint32_t magic = 0;
    std::uint32_t schema = 0;
    std::uint64_t configuration_size = 0;
    std::uint64_t configuration_hash = 0;
    std::uint32_t dependency_count = 0;
    if (!cursor.read_u32(magic) || magic != CacheMagic ||
        !cursor.read_u32(schema) || schema != CacheSchema ||
        !cursor.read_u64(configuration_size) ||
        configuration_size != key.configuration_size ||
        !cursor.read_u64(configuration_hash) ||
        configuration_hash != key.configuration_hash ||
        !cursor.read_u32(dependency_count) ||
        dependency_count > MaximumDependencyCount)
    {
        return R5ShaderCacheLookup::Miss;
    }

    for (std::uint32_t index = 0; index < dependency_count; ++index)
    {
        std::string identity;
        std::uint64_t expected_size = 0;
        std::uint64_t expected_hash = 0;
        if (!cursor.read_string(identity) ||
            !cursor.read_u64(expected_size) ||
            !cursor.read_u64(expected_hash))
        {
            return R5ShaderCacheLookup::Miss;
        }

        std::vector<std::byte> source;
        if (!resolver.load(identity, source) ||
            source.size() != expected_size ||
            r5_cache_hash(source) != expected_hash)
        {
            return R5ShaderCacheLookup::Miss;
        }
    }

    std::uint64_t object_size = 0;
    std::uint64_t object_hash = 0;
    if (!cursor.read_u64(object_size) ||
        object_size > std::numeric_limits<std::size_t>::max() ||
        !cursor.read_u64(object_hash) ||
        !cursor.read_bytes(static_cast<std::size_t>(object_size), spirv) ||
        cursor.remaining() != 0 ||
        r5_cache_hash(spirv) != object_hash ||
        !has_spirv_magic(spirv))
    {
        spirv.clear();
        return R5ShaderCacheLookup::Miss;
    }

    return R5ShaderCacheLookup::Hit;
}

bool R5ShaderCache::save(const R5ShaderCacheKey& key,
    const std::vector<xray::shader::SourceDependency>& dependencies,
    const std::vector<std::byte>& spirv) const
{
    if (!storage_ || dependencies.size() > MaximumDependencyCount ||
        !has_spirv_magic(spirv))
    {
        return false;
    }

    std::vector<std::byte> encoded;
    append_u32(encoded, CacheMagic);
    append_u32(encoded, CacheSchema);
    append_u64(encoded, key.configuration_size);
    append_u64(encoded, key.configuration_hash);
    append_u32(encoded, static_cast<std::uint32_t>(dependencies.size()));
    for (const xray::shader::SourceDependency& dependency : dependencies)
    {
        if (dependency.identity.size() > std::numeric_limits<std::uint32_t>::max())
            return false;
        append_string(encoded, dependency.identity);
        append_u64(encoded, dependency.source.size());
        append_u64(encoded, r5_cache_hash(dependency.source));
    }
    append_u64(encoded, spirv.size());
    append_u64(encoded, r5_cache_hash(spirv));
    append_data(encoded, spirv.data(), spirv.size());
    return storage_->replace(key.storage_identity, encoded);
}
}
