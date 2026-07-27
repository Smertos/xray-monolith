#include "R5ShaderCache.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
using xray::render::r5::R5ShaderSourceProvider;
using xray::render::r5::R5ShaderCache;
using xray::render::r5::R5ShaderCacheKey;
using xray::render::r5::R5ShaderCacheLookup;
using xray::render::r5::R5ShaderCacheStorage;
using xray::render::r5::R5ShaderStage;
using xray::shader::CompileRequest;
using xray::shader::SourceDependency;

struct MemoryFiles
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        auto& self = *static_cast<MemoryFiles*>(context);
        self.requests.emplace_back(path);
        const auto found = self.files.find(std::string(path));
        if (found == self.files.end())
            return false;

        const std::string& source = found->second;
        bytes.assign(reinterpret_cast<const std::byte*>(source.data()),
            reinterpret_cast<const std::byte*>(source.data() + source.size()));
        return true;
    }

    std::unordered_map<std::string, std::string> files;
    std::vector<std::string> requests;
};

struct MemoryCacheStorage final : R5ShaderCacheStorage
{
    bool read(std::string_view identity, std::vector<std::byte>& bytes) override
    {
        const auto found = entries.find(std::string(identity));
        if (found == entries.end())
            return false;
        bytes = found->second;
        return true;
    }

    bool replace(std::string_view identity, const std::vector<std::byte>& bytes) override
    {
        entries[std::string(identity)] = bytes;
        ++replace_count;
        return true;
    }

    std::unordered_map<std::string, std::vector<std::byte>> entries;
    unsigned replace_count = 0;
};

std::uint32_t test_crc32(const void* data, std::uint32_t size, std::uint32_t initial)
{
    std::uint32_t value = initial ? initial : 2166136261u;
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (std::uint32_t index = 0; index < size; ++index)
        value = (value ^ bytes[index]) * 16777619u;
    return value;
}

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

std::string as_string(const std::vector<std::byte>& bytes)
{
    return { reinterpret_cast<const char*>(bytes.data()), bytes.size() };
}

std::vector<std::byte> as_bytes(std::string_view text)
{
    return { reinterpret_cast<const std::byte*>(text.data()),
        reinterpret_cast<const std::byte*>(text.data() + text.size()) };
}

std::vector<std::byte> valid_spirv(std::byte marker = std::byte{ 0x00 })
{
    return {
        std::byte{ 0x03 }, std::byte{ 0x02 }, std::byte{ 0x23 }, std::byte{ 0x07 },
        marker, std::byte{ 0x00 }, std::byte{ 0x01 }, std::byte{ 0x00 },
    };
}

bool loads_top_level_r4_stage()
{
    MemoryFiles files;
    files.files.emplace("r3/deffer_base_flat.vs", "vertex source");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    std::vector<std::byte> source;
    return expect(provider.load_stage("deffer_base_flat", R5ShaderStage::Vertex, source),
               "R5 must load an R4 vertex stage") &&
        expect(as_string(source) == "vertex source", "top-level source bytes must be retained") &&
        expect(files.requests == std::vector<std::string>{ "r3/deffer_base_flat.vs" },
            "top-level vertex stage must use the R4 shader path");
}

bool prefers_r5_include_override()
{
    MemoryFiles files;
    files.files.emplace("r5/common.h", "r5 override");
    files.files.emplace("r3/common.h", "r4 fallback");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    std::vector<std::byte> source;
    return expect(provider.load("common.h", source), "R5 include override must load") &&
        expect(as_string(source) == "r5 override", "R5 include must win over R4") &&
        expect(files.requests == std::vector<std::string>{ "r5/common.h" },
            "resolution must stop after the R5 include succeeds");
}

bool falls_back_through_r4_and_shared_roots()
{
    MemoryFiles files;
    files.files.emplace("shared.h", "shared fallback");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    std::vector<std::byte> source;
    return expect(provider.load("./shared.h", source), "shared include fallback must load") &&
        expect(as_string(source) == "shared fallback", "shared include bytes must be retained") &&
        expect(files.requests == std::vector<std::string>{
            "r5/shared.h", "r3/shared.h", "shared.h" },
            "include resolution must probe R5, R4, then the shared root");
}

bool reports_all_missing_include_attempts()
{
    MemoryFiles files;
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    std::vector<std::byte> source;
    return expect(!provider.load("missing.h", source), "missing include must fail") &&
        expect(provider.last_attempts() == std::vector<std::string>{
            "r5/missing.h", "r3/missing.h", "missing.h" },
            "missing include diagnostics must retain every attempted path");
}

bool saves_and_restores_validated_spirv()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage, test_crc32);
    MemoryFiles files;
    files.files.emplace("r5/shared.h", "current include");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    CompileRequest request;
    request.source_name = "deffer_base_flat.vs";
    request.source = as_bytes("#inc");
    request.arguments = { L"-T", L"vs_6_0", L"-spirv" };
    const R5ShaderCacheKey key = cache.key(
        "deffer_base_flat", R5ShaderStage::Vertex, request, "DXC test");
    const std::vector<SourceDependency> dependencies = {
        { "shared.h", as_bytes("current include") },
    };
    const std::vector<std::byte> spirv = valid_spirv();

    std::vector<std::byte> restored;
    return expect(cache.save(key, dependencies, spirv), "cache save must succeed") &&
        expect(storage.replace_count == 1, "cache save must use atomic replacement") &&
        expect(cache.restore(key, provider, restored) == R5ShaderCacheLookup::Hit,
            "unchanged cache entry must restore") &&
        expect(restored == spirv, "cache hit must return the saved SPIR-V") &&
        expect(files.requests == std::vector<std::string>{ "r5/shared.h" },
            "cache restore must revalidate the include manifest");
}

bool rejects_configuration_and_include_drift()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage, test_crc32);
    MemoryFiles files;
    files.files.emplace("r5/shared.h", "original include");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    CompileRequest request;
    request.source_name = "combine_1.vs";
    request.source = as_bytes("original source");
    request.arguments = { L"-T", L"vs_6_0", L"-spirv" };
    const R5ShaderCacheKey key =
        cache.key("combine_1", R5ShaderStage::Vertex, request, "DXC test");
    const std::vector<SourceDependency> dependencies = {
        { "shared.h", as_bytes("original include") },
    };
    if (!expect(cache.save(key, dependencies, valid_spirv()), "drift fixture must save"))
        return false;

    CompileRequest changed = request;
    changed.arguments.emplace_back(L"-O3");
    const R5ShaderCacheKey changed_key =
        cache.key("combine_1", R5ShaderStage::Vertex, changed, "DXC test");
    std::vector<std::byte> restored;
    if (!expect(cache.restore(changed_key, provider, restored) == R5ShaderCacheLookup::Miss,
            "changed compile arguments must invalidate the cache"))
    {
        return false;
    }

    files.files["r5/shared.h"] = "changed include";
    return expect(cache.restore(key, provider, restored) == R5ShaderCacheLookup::Miss,
               "changed include bytes must invalidate the cache") &&
        expect(restored.empty(), "cache misses must not return stale SPIR-V");
}

bool rejects_corrupt_and_truncated_entries()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage, test_crc32);
    MemoryFiles files;
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);
    CompileRequest request;
    request.source_name = "simple_color.ps";
    request.source = as_bytes("pixel source");
    const R5ShaderCacheKey key =
        cache.key("simple_color", R5ShaderStage::Fragment, request, "DXC test");
    if (!expect(cache.save(key, {}, valid_spirv()), "corruption fixture must save"))
        return false;

    std::vector<std::byte> restored = as_bytes("stale");
    storage.entries[key.storage_identity].resize(7);
    if (!expect(cache.restore(key, provider, restored) == R5ShaderCacheLookup::Miss,
            "truncated cache entries must miss") ||
        !expect(restored.empty(), "truncated cache entries must clear output"))
    {
        return false;
    }

    cache.save(key, {}, valid_spirv());
    storage.entries[key.storage_identity].back() ^= std::byte{ 0xff };
    return expect(cache.restore(key, provider, restored) == R5ShaderCacheLookup::Miss,
               "corrupt SPIR-V payloads must miss") &&
        expect(restored.empty(), "corrupt cache entries must clear output");
}

bool replaces_entry_after_a_miss()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage, test_crc32);
    MemoryFiles files;
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);
    CompileRequest request;
    request.source_name = "editor.vs";
    request.source = as_bytes("first");
    const R5ShaderCacheKey first_key =
        cache.key("editor", R5ShaderStage::Vertex, request, "DXC test");
    if (!expect(cache.save(first_key, {}, valid_spirv()), "first cache entry must save"))
        return false;

    request.source = as_bytes("second");
    const R5ShaderCacheKey second_key =
        cache.key("editor", R5ShaderStage::Vertex, request, "DXC test");
    std::vector<std::byte> restored;
    if (!expect(cache.restore(second_key, provider, restored) == R5ShaderCacheLookup::Miss,
            "changed source must miss before recompilation"))
    {
        return false;
    }

    const std::vector<std::byte> replacement = valid_spirv(std::byte{ 0x42 });
    return expect(cache.save(second_key, {}, replacement), "replacement cache entry must save") &&
        expect(storage.replace_count == 2, "recompile must atomically replace the old entry") &&
        expect(cache.restore(second_key, provider, restored) == R5ShaderCacheLookup::Hit,
            "replacement cache entry must restore") &&
        expect(restored == replacement, "replacement must supersede the old SPIR-V");
}
}

int main()
{
    const bool passed =
        loads_top_level_r4_stage() &&
        prefers_r5_include_override() &&
        falls_back_through_r4_and_shared_roots() &&
        reports_all_missing_include_attempts() &&
        saves_and_restores_validated_spirv() &&
        rejects_configuration_and_include_drift() &&
        rejects_corrupt_and_truncated_entries() &&
        replaces_entry_after_a_miss();
    if (!passed)
        return EXIT_FAILURE;

    std::cout << "R5 shader runtime tests passed\n";
    return EXIT_SUCCESS;
}
