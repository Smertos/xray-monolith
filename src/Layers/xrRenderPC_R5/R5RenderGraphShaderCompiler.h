#pragma once

#include "R5RenderGraphShaderContract.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
using R5RenderGraphShaderReadCallback =
    bool (*)(void* context, std::string_view path, std::vector<std::byte>& bytes);

struct R5RenderGraphShaderStageArtifact
{
    R5ShaderStage stage = R5ShaderStage::Vertex;
    std::string source_identity;
    std::string entry_point;
    std::vector<std::byte> spirv;
    R5SpirvMetadata metadata;
};

struct R5RenderGraphShaderArtifact
{
    std::string node_id;
    std::vector<R5RenderGraphShaderStageArtifact> stages;
};

class R5ShaderCache;

struct R5RenderGraphShaderStatistics
{
    std::size_t compiled = 0;
    std::size_t cached = 0;
};

class R5RenderGraphShaderCompiler
{
public:
    R5RenderGraphShaderCompiler(R5RenderGraphShaderReadCallback read, void* context,
                                R5ShaderCache* cache = nullptr);
    ~R5RenderGraphShaderCompiler();

    R5RenderGraphShaderCompiler(const R5RenderGraphShaderCompiler&) = delete;
    R5RenderGraphShaderCompiler& operator=(const R5RenderGraphShaderCompiler&) = delete;

    bool available() const noexcept;
    // Whether "half" has 16 bits in the shaders that compile from now on.
    void use_half_floats(bool enabled) noexcept;
    // Subgroup operations in vertex shaders, which a device need not have.
    void use_vertex_waves(bool enabled) noexcept;
    // Counts since construction.
    const R5RenderGraphShaderStatistics& statistics() const noexcept;
    bool compile(const R5RenderGraphNode& node, const R5RenderGraphShaderContract& contract,
                 R5RenderGraphShaderArtifact& artifact, std::string& diagnostics);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace xray::render::r5
