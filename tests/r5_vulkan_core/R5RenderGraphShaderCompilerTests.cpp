#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphRuntime.h"
#include "R5ShaderCache.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace r5_render_graph_shader_compiler_tests
{
using namespace xray::render::r5;

class MemoryShaderVfs
{
public:
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        auto& self = *static_cast<MemoryShaderVfs*>(context);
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

struct TransactionalLayoutBackend
{
    static bool stage(void* context, const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        const R5RenderGraphRenderingPlan& rendering,
        std::string& diagnostics)
    {
        auto& self = *static_cast<TransactionalLayoutBackend*>(context);
        ++self.stage_calls;
        if (!self.accept_stage)
        {
            diagnostics = "test backend rejected layout staging";
            return false;
        }
        self.staged_nodes = layout.nodes.size();
        self.staged_images = resources.images.size();
        self.staged_synchronization_nodes = synchronization.nodes.size();
        self.staged_rendering_nodes = rendering.nodes.size();
        return true;
    }

    static bool publish(void* context, std::string& diagnostics)
    {
        auto& self = *static_cast<TransactionalLayoutBackend*>(context);
        ++self.publish_calls;
        if (!self.accept_publish)
        {
            diagnostics = "test backend rejected layout publication";
            return false;
        }
        return true;
    }

    static bool stage_pipelines(void* context,
        const R5RenderGraphRenderingPlan& rendering,
        std::string& diagnostics)
    {
        auto& self = *static_cast<TransactionalLayoutBackend*>(context);
        ++self.pipeline_stage_calls;
        if (!self.accept_stage)
        {
            diagnostics = "test backend rejected pipeline staging";
            return false;
        }
        self.staged_rendering_nodes = rendering.nodes.size();
        return true;
    }

    bool accept_stage = true;
    bool accept_publish = true;
    std::size_t stage_calls = 0;
    std::size_t publish_calls = 0;
    std::size_t pipeline_stage_calls = 0;
    std::size_t staged_nodes = 0;
    std::size_t staged_images = 0;
    std::size_t staged_synchronization_nodes = 0;
    std::size_t staged_rendering_nodes = 0;
};

struct FilesystemShaderVfs
{
    static bool read(void* context, std::string_view path,
        std::vector<std::byte>& bytes)
    {
        const auto& root =
            *static_cast<const std::filesystem::path*>(context);
        std::ifstream input(root / std::filesystem::path(path),
            std::ios::binary | std::ios::ate);
        if (!input)
            return false;
        const std::streamsize size = input.tellg();
        if (size < 0)
            return false;
        input.seekg(0);
        bytes.resize(static_cast<std::size_t>(size));
        return size == 0 || input.read(
            reinterpret_cast<char*>(bytes.data()), size).good();
    }
};

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

bool contains_ascii(std::span<const std::byte> bytes, std::string_view text)
{
    const auto begin = reinterpret_cast<const char*>(bytes.data());
    return std::search(begin, begin + bytes.size(), text.begin(), text.end()) !=
        begin + bytes.size();
}

// Whether the module declares the capability Float16.
bool uses_float16(std::span<const std::byte> spirv)
{
    std::vector<std::uint32_t> words(spirv.size() / sizeof(std::uint32_t));
    std::memcpy(words.data(), spirv.data(), words.size() * sizeof(std::uint32_t));
    for (std::size_t at = 5; at + 1 < words.size() && words[at] >> 16U != 0U;
        at += words[at] >> 16U)
    {
        constexpr std::uint32_t OpCapability = 2U << 16U | 17U, Float16 = 9U;
        if (words[at] == OpCapability && words[at + 1] == Float16)
            return true;
    }
    return false;
}

R5RenderGraphBinding binding(std::string resource_class)
{
    R5RenderGraphBinding result;
    result.resource_class = std::move(resource_class);
    result.visibility = {"compute"};
    return result;
}

R5RenderGraphNode compute_node()
{
    R5RenderGraphNode node;
    node.id = "cull";
    node.kind = R5RenderGraphNodeKind::Compute;
    R5RenderGraphProgram program;
    program.compute = R5RenderGraphProgramStage{"r5/tests/cull.hlsl", "main"};
    node.program = std::move(program);

    R5RenderGraphInput input;
    input.name = "instances";
    input.source = "builtin.scene.instances";
    input.type = "storage_buffer<uint>";
    input.binding = binding("storage_buffer");
    node.inputs.push_back(std::move(input));

    R5RenderGraphOutput output;
    output.name = "draws";
    output.type = "storage_buffer<uint>";
    output.binding = binding("storage_buffer");
    node.outputs.push_back(std::move(output));
    return node;
}

R5RenderGraphNode graphics_node()
{
    R5RenderGraphNode node;
    node.id = "compose";
    node.kind = R5RenderGraphNodeKind::Graphics;
    R5RenderGraphProgram program;
    program.vertex = R5RenderGraphProgramStage{"r5/tests/compose.hlsl", "vs_main"};
    program.fragment = R5RenderGraphProgramStage{"r5/tests/compose.hlsl", "ps_main"};
    node.program = std::move(program);

    R5RenderGraphOutput output;
    output.name = "color";
    output.type = "image2d<present_color>";
    output.binding = binding("color_attachment");
    output.binding->visibility = {"fragment"};
    output.binding->location = 0U;
    node.outputs.push_back(std::move(output));
    return node;
}

std::string compatible_source()
{
    return R"hlsl(
XRAY_R5_BINDING_instances StructuredBuffer<uint> instances;
XRAY_R5_BINDING_draws RWStructuredBuffer<uint> draws;

[numthreads(1, 1, 1)]
void main()
{
    draws[0] = instances[0];
}
)hlsl";
}

bool compiles_reflects_and_validates_real_spirv()
{
    MemoryShaderVfs vfs;
    vfs.files.emplace("r5/tests/cull.hlsl", compatible_source());
    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    if (!expect(compiler.available(), "the vendored DXC runtime must be available"))
        return false;

    const R5RenderGraphNode node = compute_node();
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!expect(build_r5_render_graph_shader_contract(node, contract, diagnostics),
                "the compute recipe must generate a shader contract"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    R5RenderGraphShaderArtifact artifact;
    if (!expect(compiler.compile(node, contract, artifact, diagnostics),
                "contract-aware HLSL must compile and validate"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    return expect(artifact.node_id == "cull" && artifact.stages.size() == 1U,
                  "the complete node artifact must publish atomically") &&
           expect(artifact.stages[0].metadata.descriptors.size() == 2U,
                  "real SPIR-V reflection must retain both JSON resources") &&
           expect(artifact.stages[0].metadata.descriptors[0].name == "instances" &&
                      artifact.stages[0].metadata.descriptors[0].descriptor_set == 0U,
                  "the scene-view resource must retain its frame-local binding") &&
           expect(artifact.stages[0].metadata.descriptors[1].name == "draws" &&
                      artifact.stages[0].metadata.descriptors[1].descriptor_set == 2U,
                  "the graph resource must retain its generated physical binding");
}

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
        if (read_only)
            return false;
        entries[std::string(identity)] = bytes;
        return true;
    }
    std::map<std::string, std::vector<std::byte>> entries;
    bool read_only = false;
};

bool compiles_again_only_after_a_change()
{
    MemoryShaderVfs vfs;
    vfs.files.emplace("r5/tests/cull.hlsl", R"hlsl(
#include "r5/tests/value.hlsl"
XRAY_R5_BINDING_instances StructuredBuffer<uint> instances;
XRAY_R5_BINDING_draws RWStructuredBuffer<uint> draws;
#ifdef XRAY_R5_BINDING_added
XRAY_R5_BINDING_added StructuredBuffer<uint> added;
#else
static const uint added[1] = {0};
#endif

[numthreads(1, 1, 1)]
void main()
{
    draws[0] = instances[0] + added[0] + value;
}
)hlsl");
    vfs.files.emplace("r5/tests/value.hlsl", "static const uint value = 1;\n");
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage);
    R5RenderGraphNode node = compute_node();

    R5RenderGraphShaderArtifact artifact;
    // A new compiler for each call, as after a restart of the game.
    const auto compile = [&](std::size_t compiled, std::size_t cached, const char* message)
    {
        R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs, &cache);
        R5RenderGraphShaderContract contract;
        std::string diagnostics;
        const bool succeeded = build_r5_render_graph_shader_contract(node, contract, diagnostics) &&
                               compiler.compile(node, contract, artifact, diagnostics);
        if (!succeeded)
            std::cerr << diagnostics << '\n';
        return expect(succeeded && compiler.statistics().compiled == compiled &&
                          compiler.statistics().cached == cached, message);
    };

    if (!compile(1, 0, "an empty cache must compile the shader"))
        return false;
    const R5RenderGraphShaderArtifact first = artifact;
    if (!compile(0, 1, "an unchanged shader must come from the cache") ||
        !expect(artifact.stages[0].spirv == first.stages[0].spirv &&
                    artifact.stages[0].metadata.descriptors.size() ==
                        first.stages[0].metadata.descriptors.size(),
                "a cached shader must be identical to the compiled one"))
    {
        return false;
    }

    vfs.files["r5/tests/value.hlsl"] = "static const uint value = 2;\n";
    if (!compile(1, 0, "a changed include must compile the shader"))
        return false;
    vfs.files["r5/tests/cull.hlsl"] += "// changed\n";
    if (!compile(1, 0, "a changed source must compile the shader"))
        return false;
    // Changes the generated contract but no shader file.
    R5RenderGraphInput added = node.inputs[0];
    added.name = "added";
    node.inputs.push_back(std::move(added));
    if (!compile(1, 0, "a changed contract must compile the shader"))
        return false;

    for (auto& [identity, bytes] : storage.entries)
        bytes.back() ^= std::byte{1};
    if (!compile(1, 0, "a damaged entry must compile the shader"))
        return false;

    storage.entries.clear();
    storage.read_only = true;
    return compile(1, 0, "a cache that cannot be written must not fail the shader");
}

bool half_has_16_bits_only_on_request()
{
    MemoryShaderVfs vfs;
    vfs.files.emplace("r5/tests/cull.hlsl", R"hlsl(
XRAY_R5_BINDING_instances StructuredBuffer<uint> instances;
XRAY_R5_BINDING_draws RWStructuredBuffer<uint> draws;

[numthreads(1, 1, 1)]
void main()
{
    half value = half(instances[0]);
    draws[0] = uint(value * value);
}
)hlsl");
    MemoryCacheStorage storage;
    R5ShaderCache cache(storage);
    const R5RenderGraphNode node = compute_node();
    // The second round must find both variants in the cache.
    for (const bool cached : {false, true})
    {
        for (const bool half_floats : {true, false})
        {
            R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs, &cache);
            compiler.use_half_floats(half_floats);
            R5RenderGraphShaderContract contract;
            R5RenderGraphShaderArtifact artifact;
            std::string diagnostics;
            if (!build_r5_render_graph_shader_contract(node, contract, diagnostics) ||
                !compiler.compile(node, contract, artifact, diagnostics))
            {
                std::cerr << diagnostics << '\n';
                return expect(false, "a shader with half must compile");
            }
            if (!expect(uses_float16(artifact.stages[0].spirv) == half_floats,
                    "half must have 16 bits exactly when the device has them") ||
                !expect(compiler.statistics().cached == (cached ? 1U : 0U),
                    "the cache must keep both variants apart"))
            {
                return false;
            }
        }
    }
    return true;
}

bool compiles_and_validates_real_graphics_stage_outputs()
{
    MemoryShaderVfs vfs;
    vfs.files.emplace("r5/tests/compose.hlsl", R"hlsl(
struct VertexOutput
{
    float4 position : SV_Position;
};

VertexOutput vs_main(uint vertex : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
                             vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

struct FragmentOutput
{
    XRAY_R5_COLOR_OUTPUT_color float4 color : SV_Target0;
};

FragmentOutput ps_main()
{
    FragmentOutput output;
    output.color = float4(0.25, 0.5, 0.75, 1.0);
    return output;
}
)hlsl");
    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    const R5RenderGraphNode node = graphics_node();
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!build_r5_render_graph_shader_contract(node, contract, diagnostics))
        return expect(false, "the graphics recipe must generate a shader contract");

    R5RenderGraphShaderArtifact artifact;
    if (!expect(compiler.compile(node, contract, artifact, diagnostics),
                "real vertex and fragment stages must compile and validate together"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    return expect(artifact.stages.size() == 2U,
                  "the graphics artifact must own both declared stages") &&
           expect(artifact.stages[1].metadata.interface_variables.size() == 1U &&
                      artifact.stages[1].metadata.interface_variables[0].location == 0U,
                  "the generated color-output location must survive real reflection");
}

bool rejects_drift_and_preserves_prior_artifacts()
{
    MemoryShaderVfs vfs;
    vfs.files.emplace("r5/tests/cull.hlsl", R"hlsl(
[[vk::binding(7, 2)]] StructuredBuffer<uint> instances;
[[vk::binding(0, 2)]] RWStructuredBuffer<uint> draws;
[numthreads(1, 1, 1)] void main() { draws[0] = instances[0]; }
)hlsl");
    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    const R5RenderGraphNode node = compute_node();
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!build_r5_render_graph_shader_contract(node, contract, diagnostics))
        return expect(false, "the shared compute contract must build");

    R5RenderGraphShaderArtifact artifact;
    artifact.node_id = "prior";
    if (!expect(!compiler.compile(node, contract, artifact, diagnostics),
                "reflected binding drift must reject the compiled candidate") ||
        !expect(diagnostics.find("undeclared descriptor") != std::string::npos,
                "binding drift diagnostics must identify reflected contract failure") ||
        !expect(artifact.node_id == "prior",
                "failed validation must preserve the caller's prior artifacts"))
    {
        return false;
    }

    vfs.files["r5/tests/cull.hlsl"] = "this is not valid HLSL";
    return expect(!compiler.compile(node, contract, artifact, diagnostics),
                  "DXC compilation errors must reject the candidate") &&
           expect(diagnostics.find("r5/tests/cull.hlsl") != std::string::npos,
                  "compile diagnostics must name the JSON stage source") &&
           expect(artifact.node_id == "prior",
                  "failed compilation must preserve the caller's prior artifacts");
}

bool rejects_missing_and_unsafe_stage_sources()
{
    MemoryShaderVfs vfs;
    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    R5RenderGraphNode node = compute_node();
    R5RenderGraphShaderContract contract;
    std::string diagnostics;
    if (!build_r5_render_graph_shader_contract(node, contract, diagnostics))
        return expect(false, "the shared compute contract must build");

    R5RenderGraphShaderArtifact artifact;
    if (!expect(!compiler.compile(node, contract, artifact, diagnostics),
                "missing shader sources must reject the candidate") ||
        !expect(diagnostics.find("Failed to read shader source") != std::string::npos,
                "missing-source diagnostics must explain the VFS failure"))
    {
        return false;
    }

    node.program->compute->source = "../escape.hlsl";
    return expect(!compiler.compile(node, contract, artifact, diagnostics),
                  "unsafe shader source identities must be rejected") &&
           expect(diagnostics.find("safe VFS-relative") != std::string::npos,
                  "unsafe-path diagnostics must explain the authoring error") &&
           expect(vfs.requests == std::vector<std::string>{"r5/tests/cull.hlsl"},
                  "unsafe identities must never reach the VFS callback");
}

bool compiles_as_part_of_transactional_graph_reload()
{
    MemoryShaderVfs vfs;
    vfs.files = {
        {"graphs/game.json", R"json({
            "name": "game",
            "nodeFiles": ["nodes/compose.json"],
            "outputs": {
                "frame": {
                    "source": "compose.frame",
                    "type": "image2d<present_color>"
                }
            }
        })json"},
        {"nodes/compose.json", R"json({
            "id": "compose",
            "kind": "graphics",
            "program": {
                "vertex": {"source": "r5/tests/compose.hlsl", "entry": "vs_main"},
                "fragment": {"source": "r5/tests/compose.hlsl", "entry": "ps_main"}
            },
            "outputs": {
                "frame": {
                    "type": "image2d<present_color>",
                    "extent": "swapchain",
                    "lifetime": "external",
                    "binding": {
                        "class": "color_attachment",
                        "visibility": ["fragment"],
                        "location": 0,
                        "load": "discard",
                        "store": "store"
                    }
                }
            },
            "pipeline": {
                "topology": "triangle_list",
                "cull": "none",
                "depthTest": "disabled",
                "depthWrite": false,
                "blend": false
            }
        })json"},
        {"r5/tests/compose.hlsl", R"hlsl(
struct VertexOutput { float4 position : SV_Position; };
VertexOutput vs_main(uint vertex : SV_VertexID)
{
    VertexOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}
struct FragmentOutput
{
    XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0;
};
FragmentOutput ps_main()
{
    FragmentOutput output;
    output.frame = float4(0, 0, 0, 1);
    return output;
}
)hlsl"},
    };

    R5RenderGraphShaderCompiler compiler(MemoryShaderVfs::read, &vfs);
    R5RenderGraphRuntime runtime(MemoryShaderVfs::read, &vfs, {}, &compiler);
    TransactionalLayoutBackend backend;
    std::string diagnostics;
    if (!expect(runtime.stage_reload("graphs/game.json", diagnostics,
                    TransactionalLayoutBackend::stage, &backend),
                "graph reload must compile every live shader stage") ||
        !expect(backend.stage_calls == 1U && backend.staged_nodes == 1U &&
                    backend.staged_images == 1U &&
                    backend.staged_synchronization_nodes == 1U &&
                    backend.staged_rendering_nodes == 1U,
                "graph reload must stage its complete lowered backend layout") ||
        !expect(runtime.pending() && runtime.pending()->shader_artifacts.size() == 1U &&
                    runtime.pending()->shader_artifacts[0].node_id == "compose",
                "the pending graph must own its validated SPIR-V artifacts") ||
        !expect(runtime.pending()->layout_plan &&
                    runtime.pending()->layout_plan->nodes.size() == 1U &&
                    runtime.pending()->layout_plan->nodes[0].node_id == "compose",
                "the pending graph must own its lowered shader layout plan"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    backend.accept_publish = false;
    if (!expect(!runtime.publish_pending_at_frame_boundary(diagnostics,
                    TransactionalLayoutBackend::publish, &backend),
            "backend publication failure must reject the frame-boundary swap") ||
        !expect(runtime.pending() && !runtime.active(),
            "backend publication failure must preserve the CPU pending graph"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    backend.accept_publish = true;
    if (!expect(runtime.publish_pending_at_frame_boundary(diagnostics,
                    TransactionalLayoutBackend::publish, &backend),
            "the validated graph must publish at the explicit boundary"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    const auto first_artifact = runtime.active()->shader_artifacts[0].stages[1].spirv;
    vfs.files["r5/tests/compose.hlsl"].replace(
        vfs.files["r5/tests/compose.hlsl"].find("float4(0, 0, 0, 1)"),
        std::string_view("float4(0, 0, 0, 1)").size(),
        "float4(0.25, 0, 0, 1)");
    vfs.requests.clear();
    if (!expect(runtime.stage_shader_reload(diagnostics,
                    TransactionalLayoutBackend::stage_pipelines, &backend),
            "shader-only reload must compile the active graph sources") ||
        !expect(backend.pipeline_stage_calls == 1U,
            "shader-only reload must stage only replacement pipelines") ||
        !expect(std::ranges::all_of(vfs.requests, [](const std::string& path) {
                    return path == "r5/tests/compose.hlsl";
                }),
            "shader-only reload must not reread graph JSON") ||
        !expect(runtime.pending() &&
                runtime.pending()->shader_artifacts[0].stages[1].spirv !=
                    first_artifact,
            "shader-only reload did not retain the recompiled artifact") ||
        !expect(runtime.publish_pending_at_frame_boundary(diagnostics,
                    TransactionalLayoutBackend::publish, &backend),
            "shader-only candidate must publish transactionally") ||
        !expect(runtime.active()->generation == 2U,
            "shader-only publication did not advance the CPU asset generation"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    if (!expect(runtime.stage_reload("graphs/game.json", diagnostics,
                    TransactionalLayoutBackend::stage, &backend),
                "a second valid graph must stage as a pending candidate"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const R5LoadedRenderGraph* retained_pending = runtime.pending();
    backend.accept_stage = false;
    if (!expect(!runtime.stage_reload("graphs/game.json", diagnostics,
                    TransactionalLayoutBackend::stage, &backend),
                "backend layout rejection must reject the complete graph candidate") ||
        !expect(runtime.pending() == retained_pending,
                "backend layout rejection must preserve the previous pending graph"))
    {
        return false;
    }

    backend.accept_stage = true;
    vfs.files["r5/tests/compose.hlsl"] = "invalid HLSL";
    return expect(!runtime.stage_reload("graphs/game.json", diagnostics,
                      TransactionalLayoutBackend::stage, &backend),
                  "a shader compile failure must reject the complete graph candidate") &&
           expect(runtime.active() && runtime.active()->generation == 2U &&
                      runtime.active()->shader_artifacts.size() == 1U,
                  "a failed shader reload must preserve the published generation") &&
           expect(runtime.pending() == retained_pending,
                  "a failed shader reload must preserve the staged valid candidate");
}

bool production_bootstrap_assets_compile_and_lower()
{
    std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    R5RenderGraphShaderCompiler compiler(
        FilesystemShaderVfs::read, &root);
    R5RenderGraphRuntime runtime(
        FilesystemShaderVfs::read, &root,
        {{"builtin.draw_stream.ui", "draw_stream<ui>"},
            {"builtin.frame.gamma", "float"},
            {"builtin.frame.brightness", "float"},
            {"builtin.frame.contrast", "float"}},
        &compiler);
    std::string diagnostics;
    if (!expect(runtime.stage_reload(
            "r5/rendergraphs/bootstrap.json", diagnostics),
            "the production bootstrap graph must compile and lower"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    const R5LoadedRenderGraph* pending = runtime.pending();
    return expect(pending && pending->compiled.nodes.size() == 2U &&
                pending->compiled.nodes[0].id == "main_ui" &&
                pending->compiled.nodes[1].id == "bootstrap_frame",
               "the production bootstrap graph must contain UI then present") &&
        expect(pending->shader_artifacts.size() == 1U &&
                std::ranges::all_of(pending->shader_artifacts,
                    [](const auto& artifact) {
                        return artifact.stages.size() == 2U &&
                            std::ranges::none_of(artifact.stages,
                                [](const auto& stage) {
                                    return contains_ascii(
                                        stage.spirv, "SPV_GOOGLE_");
                                });
                    }),
            "production graphics SPIR-V must omit reflection-only extensions") &&
        expect(pending->layout_plan && pending->layout_plan->nodes.size() == 1U,
            "the production bootstrap graph must lower one Vulkan node layout") &&
        expect(pending->resource_plan &&
                pending->resource_plan->images.size() == 2U &&
                pending->resource_plan->image_descriptors.size() == 1U &&
                pending->resource_plan->images[0].source ==
                    "bootstrap_frame.frame" &&
                pending->resource_plan->images[1].source ==
                    "main_ui.color" &&
                pending->resource_plan->images[1].lifetime ==
                    R5RenderGraphImageLifetime::Transient &&
                pending->resource_plan->image_descriptors[0].source ==
                    "main_ui.color" &&
                pending->resource_plan->image_descriptors[0].descriptor_set == 2U &&
                pending->resource_plan->image_descriptors[0].node_id ==
                    "bootstrap_frame",
            "the production bootstrap graph must lower its UI image and descriptor") &&
        expect(pending->synchronization_plan &&
                pending->synchronization_plan->nodes.size() == 2U &&
                pending->synchronization_plan->nodes[0].node_id == "main_ui" &&
                pending->synchronization_plan->nodes[1].node_id ==
                    "bootstrap_frame" &&
                pending->synchronization_plan->nodes[1].image_barriers.size() == 2U &&
                pending->synchronization_plan->nodes[1].image_barriers[1].source ==
                    "main_ui.color" &&
                pending->synchronization_plan->nodes[1].image_barriers[1].source_access_mask ==
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT &&
                pending->synchronization_plan->final_image_barriers.size() == 1U,
            "the production bootstrap graph must lower complete image synchronization") &&
        expect(pending->rendering_plan &&
                pending->rendering_plan->nodes.size() == 2U &&
                pending->rendering_plan->nodes[0].operation ==
                    R5RenderGraphGraphicsOperation::DrawUi &&
                pending->rendering_plan->nodes[0].stages.empty() &&
                pending->rendering_plan->nodes[0].color_attachments[0]
                        .load_operation == VK_ATTACHMENT_LOAD_OP_CLEAR &&
                pending->rendering_plan->nodes[1].stages.size() == 2U &&
                pending->rendering_plan->nodes[1].color_attachments.size() == 1U &&
                pending->rendering_plan->nodes[1].color_attachments[0].format ==
                    R5RenderGraphImageFormat::ExternalPresent,
            "the production bootstrap graph must lower dynamic-rendering plans");
}
} // namespace r5_render_graph_shader_compiler_tests

int R5RenderGraphShaderCompilerTests(int, char**)
{
    using namespace r5_render_graph_shader_compiler_tests;

    const bool passed = compiles_reflects_and_validates_real_spirv() &&
                        compiles_again_only_after_a_change() &&
                        half_has_16_bits_only_on_request() &&
                        compiles_and_validates_real_graphics_stage_outputs() &&
                        rejects_drift_and_preserves_prior_artifacts() &&
                        rejects_missing_and_unsafe_stage_sources() &&
                        compiles_as_part_of_transactional_graph_reload() &&
                        production_bootstrap_assets_compile_and_lower();
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
