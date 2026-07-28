#include "../../xrEngine/stdafx.h"
#include "R5ShaderRuntime.h"

#include <algorithm>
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
        if (std::rename(source, destination) == 0)
            return true;
        std::remove(source);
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
    const R5ShaderCacheKey key =
        cache_->key(program, request, compiler_.identity());
    if (cache_->restore(key, source_provider_, spirv) ==
        R5ShaderCacheLookup::Hit)
    {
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
