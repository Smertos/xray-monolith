#include "R5ShaderCache.h"
#include "R5ShaderCacheDirectory.h"
#include "R5LightingShaderCorpus.h"
#include "R5ShaderProgram.h"
#include "R5ShaderProgramProvider.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#if !defined(_WIN32)
#include <csignal>
#include <sys/resource.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace r5_shader_runtime_tests
{
using xray::render::r5::R5ShaderSourceProvider;
using xray::render::r5::R5ShaderCache;
using xray::render::r5::R5ShaderCacheDirectory;
using xray::render::r5::R5ShaderCacheKey;
using xray::render::r5::R5ShaderCacheLookup;
using xray::render::r5::R5ShaderCacheStorage;
using xray::render::r5::R5ShaderDefine;
using xray::render::r5::R5ShaderProgramKey;
using xray::render::r5::R5ShaderProgramProvider;
using xray::render::r5::R5ShaderStage;
using xray::render::r5::r5_lighting_shader_programs;
using xray::render::r5::r5_lighting_shader_recipes;
using xray::render::r5::run_r5_lighting_shader_census;
using xray::render::r5::make_r5_shader_compile_request;
using xray::render::r5::r5_default_r4_shader_defines;
using xray::render::r5::r5_shader_stage_profile;
using xray::render::r5::r5_shader_stage_suffix;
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

struct CapturingProgramProvider final : R5ShaderProgramProvider
{
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>&, std::string&) override
    {
        captured = program;
        return true;
    }

    R5ShaderProgramKey captured;
};

struct CensusProgramProvider final : R5ShaderProgramProvider
{
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string& diagnostics) override
    {
        requested.push_back(program.recipe_identity);
        if (program.source_identity == "shadow_direct_base")
        {
            diagnostics =
                "missing $game_shaders$/r3/shadow_direct_base.vs";
            return false;
        }
        const std::uint32_t execution_model =
            static_cast<std::uint32_t>(program.stage);
        const std::uint32_t words[] = {
            0x07230203u, 0x00010600u, 0u, 2u, 0u,
            (5u << 16u) | 15u, execution_model, 1u,
            0x6e69616du, 0u,
        };
        const auto* begin = reinterpret_cast<const std::byte*>(words);
        spirv.assign(begin, begin + sizeof(words));
        return true;
    }

    std::vector<std::string> requested;
};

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

bool preserves_r4_program_identity()
{
    const struct
    {
        R5ShaderStage stage;
        std::string_view suffix;
        std::string_view profile;
    } stages[] = {
        { R5ShaderStage::Vertex, ".vs", "vs_6_0" },
        { R5ShaderStage::TessellationControl, ".hs", "hs_6_0" },
        { R5ShaderStage::TessellationEvaluation, ".ds", "ds_6_0" },
        { R5ShaderStage::Geometry, ".gs", "gs_6_0" },
        { R5ShaderStage::Fragment, ".ps", "ps_6_0" },
        { R5ShaderStage::Compute, ".cs", "cs_6_0" },
    };
    for (const auto& expected : stages)
    {
        if (!expect(r5_shader_stage_suffix(expected.stage) == expected.suffix,
                "R5 shader stage must retain the R4 source suffix") ||
            !expect(r5_shader_stage_profile(expected.stage) == expected.profile,
                "R5 shader stage must map to its DXC profile"))
        {
            return false;
        }
    }

    R5ShaderProgramKey program;
    program.source_identity = "accum_sun";
    program.stage = R5ShaderStage::Fragment;
    program.entry_point = "main_shadowed";
    program.target_profile = "ps_6_0";
    program.defines = {
        R5ShaderDefine{ "USE_DX11", "1" },
        R5ShaderDefine{ "SUN_QUALITY", "2" },
    };
    program.recipe_identity = "accum_direct_cascade";

    const CompileRequest request =
        make_r5_shader_compile_request(program, as_bytes("shader source"));
    return expect(request.source_name == "accum_sun.ps",
               "compile request must retain source and stage identity") &&
        expect(request.arguments == std::vector<std::wstring>{
                   L"-E", L"main_shadowed", L"-T", L"ps_6_0", L"-spirv",
                   L"-fspv-target-env=vulkan1.3", L"-Zpr", L"-HV", L"2016",
                   L"-D", L"USE_DX11=1", L"-D", L"SUN_QUALITY=2" },
            "compile request must preserve entry point and ordered R4 defines");
}

bool separates_program_permutations_in_cache()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage);

    R5ShaderProgramKey base;
    base.source_identity = "accum_sun";
    base.stage = R5ShaderStage::Fragment;
    base.entry_point = "main";
    base.target_profile = "ps_6_0";
    base.defines = { R5ShaderDefine{ "USE_DX11", "1" } };
    base.recipe_identity = "accum_direct_near";
    const CompileRequest base_request =
        make_r5_shader_compile_request(base, as_bytes("shader source"));
    const R5ShaderCacheKey base_key =
        cache.key(base, base_request, "DXC test");

    R5ShaderProgramKey changed_define = base;
    changed_define.defines.emplace_back("USE_SJITTER", "1");
    const CompileRequest changed_define_request =
        make_r5_shader_compile_request(changed_define, as_bytes("shader source"));
    const R5ShaderCacheKey changed_define_key =
        cache.key(changed_define, changed_define_request, "DXC test");

    R5ShaderProgramKey changed_recipe = base;
    changed_recipe.recipe_identity = "accum_direct_far";
    const R5ShaderCacheKey changed_recipe_key =
        cache.key(changed_recipe, base_request, "DXC test");

    return expect(base_key.configuration_hash != changed_define_key.configuration_hash,
               "ordered shader defines must participate in cache identity") &&
        expect(base_key.storage_identity != changed_define_key.storage_identity,
            "define permutations must coexist in cache storage") &&
        expect(base_key.configuration_hash != changed_recipe_key.configuration_hash,
            "R4 recipe identity must participate in cache identity") &&
        expect(base_key.storage_identity != changed_recipe_key.storage_identity,
            "R4 recipes must coexist in cache storage");
}

bool routes_legacy_requests_through_typed_identity()
{
    CapturingProgramProvider provider;
    R5ShaderProgramProvider& interface = provider;
    std::vector<std::byte> spirv;
    std::string diagnostics;
    return expect(interface.load_spirv(
                      "deffer_base_flat", R5ShaderStage::Vertex,
                      spirv, diagnostics),
               "legacy shader requests must route through the typed provider") &&
        expect(provider.captured.source_identity == "deffer_base_flat",
            "compatibility requests must retain source identity") &&
        expect(provider.captured.stage == R5ShaderStage::Vertex,
            "compatibility requests must retain shader stage") &&
        expect(provider.captured.entry_point == "main",
            "compatibility requests must use the R4 default entry point") &&
        expect(provider.captured.target_profile == "vs_6_0",
            "compatibility requests must receive the mapped target profile") &&
        expect(provider.captured.defines == r5_default_r4_shader_defines(),
            "compatibility requests must retain the ordered R4 default defines");
}

bool inventories_unique_r4_lighting_recipes()
{
    const auto recipes = r5_lighting_shader_recipes();
    std::unordered_set<std::string_view> identities;
    bool has_shadow = false;
    bool has_sun = false;
    bool has_local = false;
    bool has_luminance = false;
    bool has_volumetric = false;
    bool has_combine = false;
    for (const auto& recipe : recipes)
    {
        if (!expect(identities.emplace(recipe.identity).second,
                "R4 lighting recipe identities must be unique"))
        {
            return false;
        }
        has_shadow |= recipe.identity.starts_with("shadow.");
        has_sun |= recipe.identity.starts_with("sun.");
        has_local |= recipe.identity.starts_with("local.");
        has_luminance |= recipe.identity.starts_with("luminance.");
        has_volumetric |= recipe.identity.starts_with("volumetric.");
        has_combine |= recipe.identity.starts_with("combine.");
    }
    if (!expect(has_shadow && has_sun && has_local && has_luminance &&
                has_volumetric && has_combine,
            "census must cover every R4 lighting-ledger program family"))
    {
        return false;
    }

    const std::vector<R5ShaderProgramKey> programs =
        r5_lighting_shader_programs();
    std::unordered_set<std::string> program_identities;
    bool has_last_msaa_sample = false;
    bool has_last_skinning_mode = false;
    for (const R5ShaderProgramKey& program : programs)
    {
        std::string identity = program.recipe_identity;
        identity += ':';
        identity += r5_shader_stage_suffix(program.stage);
        if (!expect(program_identities.emplace(std::move(identity)).second,
                "expanded lighting program identities must be unique"))
        {
            return false;
        }
        has_last_msaa_sample |=
            program.recipe_identity == "sun.near.msaa/sample-7" &&
            program.defines.back() == R5ShaderDefine{ "ISAMPLE", "7" };
        has_last_skinning_mode |=
            program.recipe_identity == "shadow.model_aref/skin-4" &&
            program.stage == R5ShaderStage::Vertex &&
            program.defines.back() == R5ShaderDefine{ "SKIN_4", "1" };
    }
    return expect(has_last_msaa_sample,
               "MSAA lighting recipes must expand through ISAMPLE=7") &&
        expect(has_last_skinning_mode,
            "model shadow recipes must expand through SKIN_4");
}

bool reports_census_failures_with_recipe_provenance()
{
    CensusProgramProvider provider;
    const auto expected_programs = r5_lighting_shader_programs();
    const auto results = run_r5_lighting_shader_census(provider);
    if (!expect(results.size() == expected_programs.size(),
            "census must report exactly one result per expanded program") ||
        !expect(provider.requested.size() == expected_programs.size(),
            "census must request every expanded R4 lighting program"))
    {
        return false;
    }

    for (const auto& result : results)
    {
        if (result.program.recipe_identity == "shadow.static" &&
            result.program.stage == R5ShaderStage::Vertex)
        {
            return expect(!result.compiled,
                       "missing archived sources must fail their census row") &&
                expect(result.diagnostics ==
                        "missing $game_shaders$/r3/shadow_direct_base.vs",
                    "census must retain exact source diagnostics");
        }
    }
    return expect(false, "census must retain the failing recipe identity");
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

bool loads_non_vertex_r4_stage()
{
    MemoryFiles files;
    files.files.emplace("r3/accum_volume.gs", "geometry source");
    R5ShaderSourceProvider provider(MemoryFiles::read, &files);

    std::vector<std::byte> source;
    return expect(provider.load_stage(
                      "accum_volume", R5ShaderStage::Geometry, source),
               "R5 must load non-vertex R4 graphics stages") &&
        expect(as_string(source) == "geometry source",
            "non-vertex source bytes must be retained") &&
        expect(files.requests ==
                std::vector<std::string>{ "r3/accum_volume.gs" },
            "top-level source lookup must use the stage-specific R4 suffix");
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
    R5ShaderCache cache(storage);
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
    R5ShaderCache cache(storage);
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
    R5ShaderCache cache(storage);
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

struct TemporaryDirectory
{
    TemporaryDirectory()
        : path(std::filesystem::temp_directory_path() /
              ("xray r5 cache " + std::to_string(std::random_device{}())))
    {
        std::filesystem::create_directories(path);
    }
    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::size_t files() const
    {
        return static_cast<std::size_t>(std::distance(
            std::filesystem::directory_iterator(path), std::filesystem::directory_iterator()));
    }
    void write(const char* name, std::size_t size) const
    {
        std::ofstream(path / name, std::ios::binary) << std::string(size, 'x');
    }
    std::filesystem::path path;
};

R5ShaderCacheDirectory::Locate at(std::filesystem::path path)
{
    return [path = std::move(path)] { return path; };
}

unsigned cache_reports = 0;
void count_report(const char*) { ++cache_reports; }

bool stores_entries_on_disk()
{
    const TemporaryDirectory root;
    const std::filesystem::path directory = root.path / "new" / "r5";
    cache_reports = 0;
    R5ShaderCacheDirectory cache(at(directory), count_report);
    std::vector<std::byte> restored;
    return expect(!cache.read("r5/a.hlsl.ps.1", restored) && cache_reports == 0,
               "a missing entry must miss without a report") &&
        expect(cache.replace("r5/a.hlsl.ps.1", as_bytes("first")) &&
                cache.replace("r5/a.hlsl.ps.1", as_bytes("second")) &&
                cache.read("r5/a.hlsl.ps.1", restored) && restored == as_bytes("second"),
            "a new entry must replace the old one in the same session") &&
        expect(R5ShaderCacheDirectory(at(directory)).read("r5/a.hlsl.ps.1", restored) &&
                restored == as_bytes("second"),
            "an entry must be found after a restart") &&
        expect(std::distance(std::filesystem::directory_iterator(directory), {}) == 1,
            "a write must not leave temporary files");
}

bool turns_disk_failures_into_misses()
{
    const TemporaryDirectory root;
    std::vector<std::byte> restored;

    root.write("file", 1);
    cache_reports = 0;
    R5ShaderCacheDirectory unusable(at(root.path / "file"), count_report);
    if (!expect(!unusable.replace("a", as_bytes("a")) && !unusable.replace("b", as_bytes("b")) &&
                !unusable.read("a", restored) && cache_reports == 1,
            "an unusable directory must be reported once and give misses"))
        return false;

    // The engine can run without file paths, for example in tests.
    cache_reports = 0;
    unsigned located = 0;
    R5ShaderCacheDirectory missing(
        [&located] { ++located; return std::filesystem::path(); }, count_report);
    if (!expect(located == 0 && !missing.read("a", restored) &&
                !missing.replace("a", as_bytes("a")) && located == 1 && cache_reports == 1,
            "an unknown directory must be looked up once, on first use, and give misses"))
        return false;

    // A rename that fails must delete only the file of this instance.
    const std::filesystem::path directory = root.path / "r5";
    std::filesystem::create_directories(directory / "taken.spv-cache" / "content");
    std::ofstream(directory / "taken.spv-cache.other-1.cache-tmp") << "other instance";
    R5ShaderCacheDirectory cache(at(directory), count_report);
    if (!expect(!cache.replace("taken", as_bytes("a")) &&
                std::distance(std::filesystem::directory_iterator(directory), {}) == 2 &&
                std::filesystem::exists(directory / "taken.spv-cache.other-1.cache-tmp"),
            "a failed rename must delete only its own temporary file"))
        return false;

#if !defined(_WIN32)
    // A write beyond the limit fails like one on a full disk.
    if (!cache.replace("full", as_bytes("old")))
        return expect(false, "the full-disk fixture must save");
    rlimit previous{};
    getrlimit(RLIMIT_FSIZE, &previous);
    const rlimit small{ 4096, previous.rlim_max };
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &small);
    const bool stored = cache.replace("full", std::vector<std::byte>(1 << 20));
    setrlimit(RLIMIT_FSIZE, &previous);
    std::signal(SIGXFSZ, handler);
    return expect(!stored && cache.read("full", restored) && restored == as_bytes("old") &&
               std::distance(std::filesystem::directory_iterator(directory), {}) == 3,
        "a full disk must keep the old entry and leave no temporary file");
#else
    // Only a file in use is worth 50 more attempts of at least 1 ms.
    if (!cache.replace("read-only", as_bytes("old")))
        return expect(false, "the read-only fixture must save");
    const std::filesystem::path entry = directory / "read-only.spv-cache";
    std::filesystem::permissions(entry, std::filesystem::perms::owner_read);
    auto fastest = std::chrono::steady_clock::duration::max();
    bool stored = false;
    for (int count = 0; count != 5; ++count)
    {
        const auto start = std::chrono::steady_clock::now();
        stored |= cache.replace("read-only", as_bytes("new"));
        fastest = std::min(fastest, std::chrono::steady_clock::now() - start);
    }
    const bool kept = cache.read("read-only", restored) && restored == as_bytes("old");
    std::filesystem::permissions(entry, std::filesystem::perms::owner_all);
    return expect(!stored && kept && fastest < std::chrono::milliseconds(50),
        "a read-only entry must stay, without waiting for it");
#endif
}

bool lets_instances_write_the_same_entry()
{
    const TemporaryDirectory root;
    cache_reports = 0;
    std::array<R5ShaderCacheDirectory, 2> instances = {
        R5ShaderCacheDirectory(at(root.path)), R5ShaderCacheDirectory(at(root.path)) };
    std::atomic<unsigned> failures = 0;
    std::vector<std::thread> threads;
    for (std::size_t index = 0; index != 4; ++index)
    {
        threads.emplace_back([&, index] {
            const std::vector<std::byte> content(5000 + index, std::byte(index));
            for (int count = 0; count != 100; ++count)
                failures += !instances[index % 2].replace("same", content);
        });
    }
    for (std::thread& thread : threads)
        thread.join();
    std::vector<std::byte> restored;
    return expect(failures == 0 && root.files() == 1 && instances[0].read("same", restored) &&
               restored.size() >= 5000 && restored.size() == 5000 +
                   std::to_integer<std::size_t>(restored[0]) &&
               std::ranges::count(restored, restored[0]) ==
                   static_cast<std::ptrdiff_t>(restored.size()),
        "concurrent writers must leave one complete entry");
}

bool starts_empty_above_the_size_limit()
{
    const TemporaryDirectory root;
    root.write("a.spv-cache", 600);
    root.write("b.spv-cache", 600);
    root.write("crashed.1.cache-tmp", 10);
    root.write("running.1.cache-tmp", 10);
    root.write("user.txt", 5000);
    std::filesystem::last_write_time(root.path / "crashed.1.cache-tmp",
        std::filesystem::file_time_type::clock::now() - std::chrono::hours(2));
    std::vector<std::byte> restored;
    R5ShaderCacheDirectory below(at(root.path), nullptr, 2000);
    below.read("a", restored);
    if (!expect(root.files() == 5, "a cache below the limit must stay"))
        return false;
    R5ShaderCacheDirectory above(at(root.path), nullptr, 1000);
    above.read("a", restored);
    return expect(root.files() == 2 && std::filesystem::exists(root.path / "user.txt") &&
               std::filesystem::exists(root.path / "running.1.cache-tmp"),
        "a cache above the limit must lose its entries and nothing else");
}

bool replaces_entry_after_a_miss()
{
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage);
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
} // namespace r5_shader_runtime_tests

int R5ShaderRuntimeTests(int, char**)
{
    using namespace r5_shader_runtime_tests;

    const bool passed =
        preserves_r4_program_identity() &&
        separates_program_permutations_in_cache() &&
        routes_legacy_requests_through_typed_identity() &&
        inventories_unique_r4_lighting_recipes() &&
        reports_census_failures_with_recipe_provenance() &&
        loads_top_level_r4_stage() &&
        loads_non_vertex_r4_stage() &&
        prefers_r5_include_override() &&
        falls_back_through_r4_and_shared_roots() &&
        reports_all_missing_include_attempts() &&
        saves_and_restores_validated_spirv() &&
        rejects_configuration_and_include_drift() &&
        rejects_corrupt_and_truncated_entries() &&
        stores_entries_on_disk() &&
        turns_disk_failures_into_misses() &&
        lets_instances_write_the_same_entry() &&
        starts_empty_above_the_size_limit() &&
        replaces_entry_after_a_miss();
    if (!passed)
        return EXIT_FAILURE;

    std::cout << "R5 shader runtime tests passed\n";
    return EXIT_SUCCESS;
}
