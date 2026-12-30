#pragma once

#include "R5RenderGraphRendering.h"
#include "R5RenderGraphSynchronization.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
using R5RenderGraphReadCallback = bool (*)(void* context, std::string_view path,
                                           std::vector<std::byte>& bytes);
using R5RenderGraphLayoutStageCallback = bool (*)(void* context,
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    const R5RenderGraphRenderingPlan& rendering,
    std::string& diagnostics);
using R5RenderGraphBackendPublishCallback = bool (*)(
    void* context, std::string& diagnostics);
using R5RenderGraphBackendSwitchCallback = bool (*)(void* context);
using R5RenderGraphPipelineStageCallback = bool (*)(void* context,
    const R5RenderGraphRenderingPlan& rendering, std::string& diagnostics);

bool r5_render_graph_vfs_path_is_safe(std::string_view path) noexcept;

struct R5LoadedRenderGraph
{
    std::string root_path;
    R5RenderGraphDescription description;
    R5CompiledRenderGraph compiled;
    std::vector<R5RenderGraphShaderContract> shader_contracts;
    std::vector<R5RenderGraphShaderArtifact> shader_artifacts;
    std::optional<R5RenderGraphLayoutPlan> layout_plan;
    std::optional<R5RenderGraphResourcePlan> resource_plan;
    std::optional<R5RenderGraphSynchronizationPlan> synchronization_plan;
    std::optional<R5RenderGraphRenderingPlan> rendering_plan;
    std::uint64_t generation = 0;
};

class R5RenderGraphRuntime
{
public:
    R5RenderGraphRuntime(R5RenderGraphReadCallback read, void* context,
                         std::vector<R5RenderGraphBuiltin> builtins,
                         R5RenderGraphShaderCompiler* shader_compiler = nullptr);

    // For the graphs that stage_reload reads from now on.
    void limit_barriers(R5RenderGraphBarriers limit) noexcept { barriers_ = limit; }
    bool stage_reload(std::string_view root_path, std::string& diagnostics,
        R5RenderGraphLayoutStageCallback stage_layout = nullptr,
        void* stage_context = nullptr);
    bool stage_shader_reload(std::string& diagnostics,
        R5RenderGraphPipelineStageCallback stage_pipelines = nullptr,
        void* stage_context = nullptr);
    bool publish_pending_at_frame_boundary() noexcept;
    bool publish_pending_at_frame_boundary(std::string& diagnostics,
        R5RenderGraphBackendPublishCallback publish_backend,
        void* publish_context);
    // Like the above, but keeps the replaced graph for switch_to_kept. The backend
    // must keep its part as well.
    bool publish_pending_and_keep_active(std::string& diagnostics,
        R5RenderGraphBackendPublishCallback publish_backend,
        void* publish_context);
    // Exchanges the active graph and the kept one without reading any file. Fails
    // if the kept one has another root or the backend cannot use it any more.
    bool switch_to_kept(std::string_view root_path,
        R5RenderGraphBackendSwitchCallback switch_backend, void* switch_context);
    void forget_kept() noexcept { kept_.reset(); }

    const R5LoadedRenderGraph* active() const noexcept;
    const R5LoadedRenderGraph* pending() const noexcept;

private:
    bool read_document(std::string_view path, R5RenderGraphSourceDocument& document,
                       std::string& diagnostics) const;

    R5RenderGraphBarriers barriers_ = R5RenderGraphBarriers::Batched;
    R5RenderGraphReadCallback read_ = nullptr;
    void* context_ = nullptr;
    std::vector<R5RenderGraphBuiltin> builtins_;
    R5RenderGraphShaderCompiler* shader_compiler_ = nullptr;
    std::unique_ptr<R5LoadedRenderGraph> active_;
    std::unique_ptr<R5LoadedRenderGraph> pending_;
    std::unique_ptr<R5LoadedRenderGraph> kept_;
    std::uint64_t next_generation_ = 1;
};
} // namespace xray::render::r5
