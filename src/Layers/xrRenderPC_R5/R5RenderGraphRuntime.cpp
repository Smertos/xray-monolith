#include "R5RenderGraphRuntime.h"

#include <limits>
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr std::size_t MaxGraphDocumentBytes = 4U * 1024U * 1024U;
}

bool r5_render_graph_vfs_path_is_safe(std::string_view path) noexcept
{
    if (path.empty() || path.front() == '/' || path.front() == '\\' ||
        path.find(':') != std::string_view::npos || path.find('\0') != std::string_view::npos)
    {
        return false;
    }

    std::size_t segment_begin = 0;
    while (segment_begin <= path.size())
    {
        const std::size_t segment_end = path.find_first_of("/\\", segment_begin);
        const std::string_view segment = path.substr(
            segment_begin, segment_end == std::string_view::npos ? std::string_view::npos
                                                                 : segment_end - segment_begin);
        if (segment.empty() || segment == "." || segment == "..")
            return false;
        if (segment_end == std::string_view::npos)
            break;
        segment_begin = segment_end + 1;
    }
    return true;
}

R5RenderGraphRuntime::R5RenderGraphRuntime(R5RenderGraphReadCallback read, void* context,
                                           std::vector<R5RenderGraphBuiltin> builtins,
                                           R5RenderGraphShaderCompiler* shader_compiler)
    : read_(read), context_(context), builtins_(std::move(builtins)),
      shader_compiler_(shader_compiler)
{
}

bool R5RenderGraphRuntime::read_document(std::string_view path,
                                         R5RenderGraphSourceDocument& document,
                                         std::string& diagnostics) const
{
    if (!r5_render_graph_vfs_path_is_safe(path))
    {
        diagnostics = "Render graph document path '" + std::string(path) +
                      "' is not a safe VFS-relative identity";
        return false;
    }
    if (!read_)
    {
        diagnostics = "Render graph reader is unavailable";
        return false;
    }

    std::vector<std::byte> bytes;
    if (!read_(context_, path, bytes))
    {
        diagnostics = "Failed to read render graph document '" + std::string(path) + "'";
        return false;
    }
    if (bytes.size() > MaxGraphDocumentBytes)
    {
        diagnostics = "Render graph document '" + std::string(path) + "' exceeds the 4 MiB limit";
        return false;
    }

    document.path = std::string(path);
    document.contents.clear();
    if (!bytes.empty())
    {
        const auto* begin = reinterpret_cast<const char*>(bytes.data());
        document.contents.assign(begin, begin + bytes.size());
    }
    return true;
}

bool R5RenderGraphRuntime::stage_reload(std::string_view root_path,
    std::string& diagnostics, R5RenderGraphLayoutStageCallback stage_layout,
    void* stage_context)
{
    diagnostics.clear();
    if (root_path.empty())
    {
        diagnostics = "Render graph root path is empty";
        return false;
    }

    R5RenderGraphSourceDocument root;
    if (!read_document(root_path, root, diagnostics))
        return false;

    R5RenderGraphDescription root_description;
    if (!parse_r5_render_graph_root(root, root_description, diagnostics))
        return false;

    std::vector<R5RenderGraphSourceDocument> node_documents;
    node_documents.reserve(root_description.node_files.size());
    for (const std::string& node_path : root_description.node_files)
    {
        R5RenderGraphSourceDocument node;
        if (!read_document(node_path, node, diagnostics))
            return false;
        node_documents.push_back(std::move(node));
    }

    auto candidate = std::make_unique<R5LoadedRenderGraph>();
    candidate->root_path = std::string(root_path);
    if (!parse_r5_render_graph(root, node_documents, candidate->description, diagnostics))
        return false;
    candidate->description.barriers = std::min(candidate->description.barriers, barriers_);
    if (!compile_r5_render_graph(candidate->description, builtins_, candidate->compiled,
                                 diagnostics))
    {
        return false;
    }
    candidate->shader_contracts.reserve(candidate->compiled.nodes.size());
    for (const R5CompiledRenderGraphNode& compiled_node : candidate->compiled.nodes)
    {
        const R5RenderGraphNode& node =
            candidate->description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        R5RenderGraphShaderContract shader_contract;
        if (!build_r5_render_graph_shader_contract(node, shader_contract, diagnostics))
            return false;
        candidate->shader_contracts.push_back(std::move(shader_contract));
    }
    if (!link_r5_render_graph_shader_contracts(candidate->shader_contracts, diagnostics))
        return false;

    if (shader_compiler_)
    {
        candidate->shader_artifacts.reserve(candidate->shader_contracts.size());
        std::size_t contract_index = 0;
        for (const R5CompiledRenderGraphNode& compiled_node : candidate->compiled.nodes)
        {
            const R5RenderGraphNode& node =
                candidate->description.nodes[compiled_node.description_index];
            if (!node.program)
                continue;
            R5RenderGraphShaderArtifact shader_artifact;
            if (!shader_compiler_->compile(node, candidate->shader_contracts[contract_index++],
                                           shader_artifact, diagnostics))
            {
                return false;
            }
            candidate->shader_artifacts.push_back(std::move(shader_artifact));
        }

        R5RenderGraphLayoutPlan layout_plan;
        if (!build_r5_render_graph_layout_plan(candidate->shader_contracts,
                                               candidate->shader_artifacts, layout_plan,
                                               diagnostics))
        {
            return false;
        }
        candidate->layout_plan = std::move(layout_plan);
        R5RenderGraphResourcePlan resource_plan;
        if (!build_r5_render_graph_resource_plan(candidate->description,
                candidate->compiled, *candidate->layout_plan,
                resource_plan, diagnostics))
        {
            return false;
        }
        candidate->resource_plan = std::move(resource_plan);
        R5RenderGraphSynchronizationPlan synchronization_plan;
        if (!build_r5_render_graph_synchronization_plan(
                candidate->description, candidate->compiled,
                *candidate->resource_plan, synchronization_plan, diagnostics))
        {
            return false;
        }
        candidate->synchronization_plan = std::move(synchronization_plan);
        R5RenderGraphRenderingPlan rendering_plan;
        if (!build_r5_render_graph_rendering_plan(candidate->description,
                candidate->compiled, *candidate->resource_plan,
                candidate->shader_artifacts, rendering_plan, diagnostics))
        {
            return false;
        }
        candidate->rendering_plan = std::move(rendering_plan);
    }

    if (stage_layout)
    {
        if (!candidate->layout_plan || !candidate->resource_plan ||
            !candidate->synchronization_plan || !candidate->rendering_plan)
        {
            diagnostics =
                "Render-graph candidate has no Vulkan plan to stage";
            return false;
        }
        if (!stage_layout(stage_context, *candidate->layout_plan,
                *candidate->resource_plan, *candidate->synchronization_plan,
                *candidate->rendering_plan, diagnostics))
        {
            if (diagnostics.empty())
                diagnostics = "Render-graph backend rejected the candidate layout";
            return false;
        }
    }

    pending_ = std::move(candidate);
    return true;
}

bool R5RenderGraphRuntime::stage_shader_reload(std::string& diagnostics,
    R5RenderGraphPipelineStageCallback stage_pipelines, void* stage_context)
{
    diagnostics.clear();
    if (!active_)
    {
        diagnostics = "No active render graph can reload shaders";
        return false;
    }
    if (!shader_compiler_ || !active_->layout_plan ||
        !active_->resource_plan || !active_->synchronization_plan ||
        !active_->rendering_plan)
    {
        diagnostics = "The active render graph has no reloadable shader plan";
        return false;
    }

    auto candidate = std::make_unique<R5LoadedRenderGraph>(*active_);
    candidate->shader_artifacts.clear();
    candidate->shader_artifacts.reserve(candidate->shader_contracts.size());
    std::size_t contract_index = 0;
    for (const R5CompiledRenderGraphNode& compiled_node : candidate->compiled.nodes)
    {
        const R5RenderGraphNode& node =
            candidate->description.nodes[compiled_node.description_index];
        if (!node.program)
            continue;
        if (contract_index >= candidate->shader_contracts.size())
        {
            diagnostics = "The active render graph has an incomplete shader contract set";
            return false;
        }
        R5RenderGraphShaderArtifact artifact;
        if (!shader_compiler_->compile(node,
                candidate->shader_contracts[contract_index++], artifact,
                diagnostics))
        {
            return false;
        }
        candidate->shader_artifacts.push_back(std::move(artifact));
    }
    if (contract_index != candidate->shader_contracts.size())
    {
        diagnostics = "The active render graph has an inconsistent shader contract set";
        return false;
    }

    R5RenderGraphLayoutPlan layout;
    if (!build_r5_render_graph_layout_plan(candidate->shader_contracts,
            candidate->shader_artifacts, layout, diagnostics))
    {
        return false;
    }
    if (layout != *active_->layout_plan)
    {
        diagnostics =
            "Shader reload changed the active render-graph resource ABI; reload the graph instead";
        return false;
    }
    R5RenderGraphRenderingPlan rendering;
    if (!build_r5_render_graph_rendering_plan(candidate->description,
            candidate->compiled, *candidate->resource_plan,
            candidate->shader_artifacts, rendering, diagnostics))
    {
        return false;
    }
    if (stage_pipelines &&
        !stage_pipelines(stage_context, rendering, diagnostics))
    {
        if (diagnostics.empty())
            diagnostics = "Render-graph backend rejected the shader pipelines";
        return false;
    }
    candidate->layout_plan = std::move(layout);
    candidate->rendering_plan = std::move(rendering);
    pending_ = std::move(candidate);
    return true;
}

bool R5RenderGraphRuntime::publish_pending_at_frame_boundary() noexcept
{
    if (!pending_ ||
        next_generation_ == std::numeric_limits<std::uint64_t>::max())
        return false;
    pending_->generation = next_generation_++;
    active_ = std::move(pending_);
    kept_.reset();
    return true;
}

bool R5RenderGraphRuntime::publish_pending_at_frame_boundary(
    std::string& diagnostics,
    R5RenderGraphBackendPublishCallback publish_backend,
    void* publish_context)
{
    diagnostics.clear();
    if (!pending_ ||
        next_generation_ == std::numeric_limits<std::uint64_t>::max())
    {
        diagnostics = !pending_ ?
            "No pending render graph can be published" :
            "Render-graph generation counter overflowed";
        return false;
    }
    if (publish_backend &&
        !publish_backend(publish_context, diagnostics))
    {
        if (diagnostics.empty())
            diagnostics = "Render-graph backend rejected publication";
        return false;
    }
    pending_->generation = next_generation_++;
    active_ = std::move(pending_);
    kept_.reset();
    return true;
}

bool R5RenderGraphRuntime::publish_pending_and_keep_active(
    std::string& diagnostics,
    R5RenderGraphBackendPublishCallback publish_backend,
    void* publish_context)
{
    std::unique_ptr<R5LoadedRenderGraph> replaced = std::move(active_);
    if (!publish_pending_at_frame_boundary(diagnostics, publish_backend, publish_context))
    {
        active_ = std::move(replaced);
        return false;
    }
    kept_ = std::move(replaced);
    return true;
}

bool R5RenderGraphRuntime::switch_to_kept(std::string_view root_path,
    R5RenderGraphBackendSwitchCallback switch_backend, void* switch_context)
{
    if (!kept_ || kept_->root_path != root_path || !switch_backend(switch_context))
        return false;
    std::swap(active_, kept_);
    return true;
}

const R5LoadedRenderGraph* R5RenderGraphRuntime::active() const noexcept
{
    return active_.get();
}

const R5LoadedRenderGraph* R5RenderGraphRuntime::pending() const noexcept
{
    return pending_.get();
}
} // namespace xray::render::r5
