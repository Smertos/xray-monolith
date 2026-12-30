#include "R5RenderGraphShaderCompiler.h"

#include "R5ShaderCache.h"
#include "R5ShaderProgram.h"
#include "R5ShaderSourceProvider.h"
#include "ShaderCompiler.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <span>
#include <utility>

namespace xray::render::r5
{
namespace
{
bool safe_vfs_path(std::string_view path) noexcept
{
    if (path.empty() || path.front() == '/' || path.front() == '\\' ||
        path.find(':') != std::string_view::npos || path.find('\0') != std::string_view::npos)
    {
        return false;
    }

    std::size_t begin = 0;
    while (begin <= path.size())
    {
        const std::size_t end = path.find_first_of("/\\", begin);
        const std::string_view segment = path.substr(
            begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
        if (segment.empty() || segment == "." || segment == "..")
            return false;
        if (end == std::string_view::npos)
            break;
        begin = end + 1;
    }
    return true;
}

const R5RenderGraphProgramStage* node_stage(const R5RenderGraphNode& node,
                                           R5ShaderStage stage) noexcept
{
    if (!node.program)
        return nullptr;
    switch (stage)
    {
    case R5ShaderStage::Vertex:
        return node.program->vertex ? &*node.program->vertex : nullptr;
    case R5ShaderStage::Fragment:
        return node.program->fragment ? &*node.program->fragment : nullptr;
    case R5ShaderStage::Compute:
        return node.program->compute ? &*node.program->compute : nullptr;
    case R5ShaderStage::TessellationControl:
    case R5ShaderStage::TessellationEvaluation:
    case R5ShaderStage::Geometry:
        return nullptr;
    }
    return nullptr;
}

std::vector<std::byte> prepend_contract(std::string_view contract,
                                        const std::vector<std::byte>& source)
{
    std::string prefix(contract);
    prefix += "\n#line 1\n";

    std::vector<std::byte> combined;
    combined.reserve(prefix.size() + source.size());
    combined.insert(combined.end(), reinterpret_cast<const std::byte*>(prefix.data()),
                    reinterpret_cast<const std::byte*>(prefix.data() + prefix.size()));
    combined.insert(combined.end(), source.begin(), source.end());
    return combined;
}

bool reflect_stage(R5RenderGraphShaderStageArtifact& stage, std::string& diagnostics)
{
    if (stage.spirv.empty() || stage.spirv.size() % sizeof(std::uint32_t) != 0)
    {
        diagnostics = "malformed SPIR-V";
        return false;
    }
    const auto* words = reinterpret_cast<const std::uint32_t*>(stage.spirv.data());
    return reflect_r5_spirv(std::span{words, stage.spirv.size() / sizeof(std::uint32_t)},
                            stage.metadata, diagnostics);
}
} // namespace

struct R5RenderGraphShaderCompiler::Impl
{
    Impl(R5RenderGraphShaderReadCallback read_callback, void* callback_context,
         R5ShaderCache* shader_cache)
        : read(read_callback), context(callback_context), cache(shader_cache),
          includes(read_callback, callback_context)
    {
    }

    R5RenderGraphShaderReadCallback read = nullptr;
    void* context = nullptr;
    R5ShaderCache* cache = nullptr;
    R5RenderGraphShaderStatistics statistics;
    bool half_floats = false;
    bool vertex_waves = false;
    xray::shader::DxcCompiler compiler;
    R5ShaderSourceProvider includes;
};

R5RenderGraphShaderCompiler::R5RenderGraphShaderCompiler(R5RenderGraphShaderReadCallback read,
                                                         void* context, R5ShaderCache* cache)
    : impl_(std::make_unique<Impl>(read, context, cache))
{
}

R5RenderGraphShaderCompiler::~R5RenderGraphShaderCompiler() = default;

bool R5RenderGraphShaderCompiler::available() const noexcept
{
    return impl_->compiler.available();
}

void R5RenderGraphShaderCompiler::use_half_floats(bool enabled) noexcept
{
    impl_->half_floats = enabled;
}

void R5RenderGraphShaderCompiler::use_vertex_waves(bool enabled) noexcept
{
    impl_->vertex_waves = enabled;
}

const R5RenderGraphShaderStatistics& R5RenderGraphShaderCompiler::statistics() const noexcept
{
    return impl_->statistics;
}

bool R5RenderGraphShaderCompiler::compile(const R5RenderGraphNode& node,
                                          const R5RenderGraphShaderContract& contract,
                                          R5RenderGraphShaderArtifact& artifact,
                                          std::string& diagnostics)
{
    diagnostics.clear();
    if (node.id != contract.node_id)
    {
        diagnostics = "Shader contract for node '" + contract.node_id +
                      "' cannot compile node '" + node.id + "'";
        return false;
    }
    if (!impl_->compiler.available())
    {
        diagnostics = "Microsoft DXC is unavailable for render-graph shader compilation";
        return false;
    }
    if (!impl_->read)
    {
        diagnostics = "Render-graph shader reader is unavailable";
        return false;
    }

    R5RenderGraphShaderArtifact candidate;
    candidate.node_id = node.id;
    candidate.stages.reserve(contract.stages.size());
    for (const R5RenderGraphShaderStageContract& expected : contract.stages)
    {
        const R5RenderGraphProgramStage* source_stage = node_stage(node, expected.stage);
        if (!source_stage || source_stage->entry != expected.entry_point)
        {
            diagnostics = "Node '" + node.id + "' program no longer matches its shader contract";
            return false;
        }
        if (!safe_vfs_path(source_stage->source))
        {
            diagnostics = "Shader source '" + source_stage->source +
                          "' is not a safe VFS-relative identity";
            return false;
        }

        std::vector<std::byte> source;
        if (!impl_->read(impl_->context, source_stage->source, source))
        {
            diagnostics = "Failed to read shader source '" + source_stage->source + "'";
            return false;
        }

        R5ShaderProgramKey program;
        program.source_identity = source_stage->source;
        program.stage = expected.stage;
        program.entry_point = expected.entry_point;
        program.target_profile = std::string(r5_shader_stage_profile(expected.stage));
        program.recipe_identity = "render_graph";
        program.half_floats = impl_->half_floats;
        if (impl_->vertex_waves && expected.stage == R5ShaderStage::Vertex)
            program.defines.push_back({"XRAY_R5_VERTEX_WAVES", "1"});
        xray::shader::CompileRequest request = make_r5_shader_compile_request(
            program, prepend_contract(contract.generated_hlsl, source));
        request.source_name = source_stage->source;

        R5RenderGraphShaderStageArtifact stage;
        stage.stage = expected.stage;
        stage.source_identity = source_stage->source;
        stage.entry_point = expected.entry_point;

        // The request holds the generated contract, and the cache entry the
        // checksum of every include, so a change to either compiles again.
        R5ShaderCacheKey key;
        if (impl_->cache)
            key = impl_->cache->key(program, request, impl_->compiler.identity());
        if (impl_->cache &&
            impl_->cache->restore(key, impl_->includes, stage.spirv) == R5ShaderCacheLookup::Hit &&
            reflect_stage(stage, diagnostics))
        {
            ++impl_->statistics.cached;
            candidate.stages.push_back(std::move(stage));
            continue;
        }
        diagnostics.clear();

        xray::shader::CompileResult result = impl_->compiler.compile(request, impl_->includes);
        if (!result.succeeded())
        {
            diagnostics = "Failed to compile shader source '" + source_stage->source + "'";
            if (!result.diagnostics.empty())
            {
                diagnostics += ":\n";
                diagnostics += result.diagnostics;
            }
            return false;
        }
        ++impl_->statistics.compiled;

        stage.spirv = std::move(result.object);
        if (!reflect_stage(stage, diagnostics))
        {
            diagnostics = "Failed to reflect shader source '" + source_stage->source +
                          "': " + diagnostics;
            return false;
        }
        if (impl_->cache)
            impl_->cache->save(key, result.dependencies, stage.spirv);
        candidate.stages.push_back(std::move(stage));
    }

    std::vector<R5SpirvMetadata> metadata;
    metadata.reserve(candidate.stages.size());
    std::ranges::transform(candidate.stages, std::back_inserter(metadata),
                           [](const auto& stage) { return stage.metadata; });
    if (!validate_r5_render_graph_shader_contract(contract, metadata, diagnostics))
        return false;

    artifact = std::move(candidate);
    return true;
}
} // namespace xray::render::r5
