#include "../../xrEngine/stdafx.h"
#include "R5ShaderRuntime.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

namespace xray::render::r5
{
namespace
{
std::string cache_path(std::string_view identity)
{
    std::string filename(identity);
    std::replace(filename.begin(), filename.end(), '/', '_');
    std::replace(filename.begin(), filename.end(), '\\', '_');
    return "shaders_cache\\r5\\" + filename + ".spv-cache";
}

void apply_spirv_compatibility_rewrites(
    std::string_view identity, std::vector<std::byte>& bytes)
{
    std::string canonical(identity);
    std::replace(canonical.begin(), canonical.end(), '\\', '/');
    if (canonical != "r3/shadow.h")
        return;

    // SPIR-V requires Texture2D.Load's optional offset operand to be an
    // immediate constant. R4 computes the same texel address with loop
    // variables, so fold that offset into the integer coordinate instead.
    constexpr std::string_view r4_load =
        "s_smap.Load( uv, int2( col, row ) ).x";
    constexpr std::string_view spirv_load =
        "s_smap.Load( uv + int3( col, row, 0 ) ).x";
    std::string source(
        reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const std::size_t position = source.find(r4_load);
    if (position == std::string::npos)
        return;
    source.replace(position, r4_load.size(), spirv_load);
    bytes.assign(reinterpret_cast<const std::byte*>(source.data()),
        reinterpret_cast<const std::byte*>(source.data() + source.size()));
}

bool remap_spirv_binding(std::vector<std::byte>& spirv,
    std::string_view resource_name, std::uint32_t binding)
{
    constexpr std::uint32_t SpirvMagic = 0x07230203u;
    constexpr std::uint16_t OpName = 5;
    constexpr std::uint16_t OpDecorate = 71;
    constexpr std::uint32_t DecorationBinding = 33;
    if (spirv.size() < 5 * sizeof(std::uint32_t) ||
        spirv.size() % sizeof(std::uint32_t) != 0)
    {
        return false;
    }
    std::vector<std::uint32_t> words(
        spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), spirv.size());
    if (words.front() != SpirvMagic)
        return false;

    std::uint32_t resource_id = 0;
    for (std::size_t offset = 5; offset < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[offset] >> 16u);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[offset] & 0xffffu);
        if (word_count == 0 || offset + word_count > words.size())
            return false;
        if (opcode == OpName && word_count >= 3)
        {
            const char* name = reinterpret_cast<const char*>(
                words.data() + offset + 2);
            const std::size_t capacity =
                static_cast<std::size_t>(word_count - 2) *
                sizeof(std::uint32_t);
            const std::size_t length = strnlen(name, capacity);
            if (length == resource_name.size() &&
                std::memcmp(name, resource_name.data(), length) == 0)
            {
                resource_id = words[offset + 1];
                break;
            }
        }
        offset += word_count;
    }
    if (resource_id == 0)
        return false;
    for (std::size_t offset = 5; offset < words.size();)
    {
        const std::uint16_t word_count =
            static_cast<std::uint16_t>(words[offset] >> 16u);
        const std::uint16_t opcode =
            static_cast<std::uint16_t>(words[offset] & 0xffffu);
        if (word_count == 0 || offset + word_count > words.size())
            return false;
        if (opcode == OpDecorate && word_count >= 4 &&
            words[offset + 1] == resource_id &&
            words[offset + 2] == DecorationBinding)
        {
            words[offset + 3] = binding;
            std::memcpy(spirv.data(), words.data(), spirv.size());
            return true;
        }
        offset += word_count;
    }
    return false;
}

bool apply_program_binding_compatibility(
    const R5ShaderProgramKey& program, std::vector<std::byte>& spirv)
{
    if (program.stage == R5ShaderStage::Fragment &&
        program.source_identity == "accum_emissive_det")
    {
        // The emissive descriptor set already reserves binding 0 for the
        // per-draw PDA globals. Keep the complete reflected block there so
        // the shadow pipelines can continue sharing this pipeline layout.
        return remap_spirv_binding(spirv, "$Globals", 0);
    }
    if (program.stage != R5ShaderStage::Vertex)
        return true;
    std::uint32_t binding = 0;
    if (program.source_identity == "accum_volume" &&
        (program.recipe_identity.starts_with("local.spot.normal.") ||
            program.recipe_identity.starts_with(
                "local.spot.fullsize.")))
    {
        binding = 61;
    }
    else if (program.source_identity == "accum_sun" ||
        program.source_identity == "shadow_direct_model" ||
        program.source_identity == "shadow_direct_base")
    {
        binding = 60;
    }
    else
    {
        return true;
    }
    return remap_spirv_binding(
        spirv, "dynamic_transforms", binding);
}

}

class R5ShaderRuntime::Storage final : public R5ShaderCacheStorage
{
public:
    bool read(std::string_view identity, std::vector<std::byte>& bytes) override
    {
        bytes.clear();
        const std::string relative = cache_path(identity);
        IReader* reader = FS.r_open("$app_data_root$", relative.c_str());
        if (!reader)
            return false;
        if (reader->length() > std::numeric_limits<std::size_t>::max())
        {
            FS.r_close(reader);
            return false;
        }
        const auto* begin = static_cast<const std::byte*>(reader->pointer());
        bytes.assign(begin, begin + reader->length());
        FS.r_close(reader);
        return true;
    }

    bool replace(std::string_view identity,
        const std::vector<std::byte>& bytes) override
    {
        const std::string relative = cache_path(identity);
        const std::string temporary = relative + ".tmp";
        IWriter* writer = FS.w_open("$app_data_root$", temporary.c_str());
        if (!writer)
            return false;
        if (!writer->valid())
        {
            FS.w_close(writer);
            return false;
        }
        if (!bytes.empty())
            writer->w(bytes.data(), static_cast<u32>(bytes.size()));
        FS.w_close(writer);

        string_path source = {};
        string_path destination = {};
        FS.update_path(source, "$app_data_root$", temporary.c_str());
        FS.update_path(destination, "$app_data_root$", relative.c_str());
#if defined(_WIN32)
        if (MoveFileExA(source, destination,
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            return true;
        }
        DeleteFileA(source);
#else
        // The locator knows the name on disk and registers the new entry, so
        // later reads in this session find it.
        if (FS.file_rename(source, destination, true))
            return true;
        FS.file_delete(destination);
#endif
        return false;
    }
};

R5ShaderRuntime::R5ShaderRuntime()
    : storage_(std::make_unique<Storage>()),
      source_provider_(read_shader, this)
{
    cache_ = std::make_unique<R5ShaderCache>(
        *storage_, static_cast<R5ShaderCrc32>(&crc32));
}

R5ShaderRuntime::~R5ShaderRuntime() = default;

bool R5ShaderRuntime::available() const noexcept
{
    return compiler_.available();
}

bool R5ShaderRuntime::read_shader(void*, std::string_view path,
    std::vector<std::byte>& bytes)
{
    bytes.clear();
    std::string vfs_path(path);
    std::replace(vfs_path.begin(), vfs_path.end(), '/', '\\');
    IReader* reader = FS.r_open("$game_shaders$", vfs_path.c_str());
    if (!reader)
        return false;
    const auto* begin = static_cast<const std::byte*>(reader->pointer());
    bytes.assign(begin, begin + reader->length());
    FS.r_close(reader);
    apply_spirv_compatibility_rewrites(path, bytes);
    return true;
}

bool R5ShaderRuntime::load_spirv(const R5ShaderProgramKey& program,
    std::vector<std::byte>& spirv,
    std::string& diagnostics)
{
    spirv.clear();
    diagnostics.clear();
    if (!compiler_.available())
    {
        diagnostics =
            "Microsoft DXC v1.9.2602.24 is unavailable; expected dxcompiler.dll beside AnomalyR5.exe";
        return false;
    }

    std::vector<std::byte> source;
    if (!source_provider_.load_stage(
            program.source_identity, program.stage, source))
    {
        diagnostics = "missing $game_shaders$/r3/";
        diagnostics.append(program.source_identity);
        diagnostics += r5_shader_stage_suffix(program.stage);
        return false;
    }

    xray::shader::CompileRequest request =
        make_r5_shader_compile_request(program, std::move(source));
    if (program.stage == R5ShaderStage::Vertex &&
        program.source_identity == "stub_notransform_t")
    {
        request.arguments.emplace_back(L"-fvk-invert-y");
    }
    if (program.stage == R5ShaderStage::Vertex &&
        program.source_identity == "accum_volume")
    {
        // R4 supplies the vertex-stage screen texgen independently from the
        // fragment-stage light constants. DXC otherwise aliases both
        // stage-local $Globals blocks at binding 42.
        request.arguments.emplace_back(L"-fvk-bind-globals");
        request.arguments.emplace_back(L"60");
        request.arguments.emplace_back(L"0");
    }
    if (program.stage == R5ShaderStage::Vertex &&
        program.source_identity == "accum_sun")
    {
        // The implicit transform binding is remapped after compilation.
        request.arguments.emplace_back(L"-fvk-bind-globals");
        request.arguments.emplace_back(L"61");
        request.arguments.emplace_back(L"0");
    }
    const R5ShaderCacheKey key =
        cache_->key(program, request, compiler_.identity());
    if (cache_->restore(key, source_provider_, spirv) ==
        R5ShaderCacheLookup::Hit)
    {
        if (!apply_program_binding_compatibility(program, spirv))
        {
            diagnostics =
                "Failed to remap the R4 dynamic_transforms SPIR-V binding";
            spirv.clear();
            return false;
        }
        Msg("* R5 shader cache hit: %.*s (%s)",
            static_cast<int>(program.source_identity.size()),
            program.source_identity.data(),
            r5_shader_stage_name(program.stage).data());
        return true;
    }

    Msg("* R5 shader compile: %.*s (%s)",
        static_cast<int>(program.source_identity.size()),
        program.source_identity.data(),
        r5_shader_stage_name(program.stage).data());
    xray::shader::CompileResult result =
        compiler_.compile(request, source_provider_);
    diagnostics = std::move(result.diagnostics);
    if (!result.succeeded())
    {
        if (!source_provider_.last_attempts().empty())
        {
            diagnostics += "\ninclude attempts:";
            for (const std::string& attempt : source_provider_.last_attempts())
            {
                diagnostics += "\n  $game_shaders$/";
                diagnostics += attempt;
            }
        }
        return false;
    }

    spirv = std::move(result.object);
    if (!apply_program_binding_compatibility(program, spirv))
    {
        diagnostics =
            "Failed to remap the R4 dynamic_transforms SPIR-V binding";
        spirv.clear();
        return false;
    }
    if (!cache_->save(key, result.dependencies, spirv))
    {
        Msg("! R5 shader cache write failed: %.*s (%s)",
            static_cast<int>(program.source_identity.size()),
            program.source_identity.data(),
            r5_shader_stage_name(program.stage).data());
    }
    return true;
}
}
