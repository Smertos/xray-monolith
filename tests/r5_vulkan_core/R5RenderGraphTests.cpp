#include "R5RenderGraph.h"
#include "R5RenderGraphRuntime.h"

#include <cstddef>
#include <iostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace r5_render_graph_tests
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

struct MemoryGraphVfs
{
    static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
    {
        auto& self = *static_cast<MemoryGraphVfs*>(context);
        self.requests.emplace_back(path);
        const auto found = self.files.find(std::string(path));
        if (found == self.files.end())
            return false;
        const std::string& contents = found->second;
        bytes.assign(reinterpret_cast<const std::byte*>(contents.data()),
                     reinterpret_cast<const std::byte*>(contents.data() + contents.size()));
        return true;
    }

    std::unordered_map<std::string, std::string> files;
    std::vector<std::string> requests;
};

R5RenderGraphSourceDocument root_document()
{
    return {
        "graphs/game.json",
        R"json({
            "name": "game",
            "nodeFiles": [
                "nodes/compose.json",
                "nodes/dead.json",
                "nodes/gbuffer.json",
                "nodes/cull.json"
            ],
            "outputs": {
                "frame": {
                    "source": "compose.frame",
                    "type": "image2d<present_color>"
                }
            }
        })json",
    };
}

std::vector<R5RenderGraphSourceDocument> node_documents()
{
    return {
        {
            "nodes/cull.json",
            R"json({
                "id": "cull",
                "kind": "compute",
                "program": {
                    "compute": {"source": "shaders/cull.hlsl", "entry": "main"}
                },
                "inputs": {
                    "instances": {
                        "source": "builtin.scene.instances",
                        "type": "storage_buffer<InstanceRecord>",
                        "binding": {"class": "storage_buffer", "visibility": ["compute"]}
                    }
                },
                "pushConstants": {
                    "type": "CullConstants",
                    "visibility": ["compute"],
                    "values": {
                        "viewIndex": {"source": "builtin.frame.viewIndex", "type": "uint"}
                    }
                },
                "outputs": {
                    "draws": {
                        "type": "draw_stream<opaque>",
                        "binding": {"class": "storage_buffer", "visibility": ["compute"]}
                    }
                }
            })json",
        },
        {
            "nodes/gbuffer.json",
            R"json({
                "id": "gbuffer",
                "kind": "graphics",
                "program": {
                    "vertex": {"source": "shaders/gbuffer.hlsl", "entry": "vs_main"},
                    "fragment": {"source": "shaders/gbuffer.hlsl", "entry": "ps_main"}
                },
                "work": {
                    "source": "cull.draws",
                    "type": "draw_stream<opaque>",
                    "operation": "draw_indexed_indirect"
                },
                "inputs": {
                    "vertices": {
                        "source": "builtin.geometry.vertices",
                        "type": "storage_buffer<PulledVertexData>",
                        "binding": {"class": "storage_buffer", "visibility": ["vertex"]}
                    },
                    "materials": {
                        "source": "builtin.bindless.sampledImages",
                        "type": "sampled_image_array",
                        "binding": {"class": "sampled_image_array", "count": 4096, "visibility": ["fragment"]}
                    }
                },
                "outputs": {
                    "color": {
                        "type": "image2d<scene_color>",
                        "extent": "frame",
                        "binding": {
                            "class": "color_attachment",
                            "location": 0,
                            "load": "clear",
                            "store": "store"
                        }
                    }
                },
                "pipeline": {
                    "topology": "triangle_list",
                    "cull": "back",
                    "frontFace": "clockwise",
                    "depthTest": "greater_equal",
                    "depthWrite": true,
                    "blend": false
                }
            })json",
        },
        {
            "nodes/compose.json",
            R"json({
                "id": "compose",
                "kind": "graphics",
                "program": {
                    "vertex": {"source": "shaders/fullscreen.hlsl", "entry": "vs_main"},
                    "fragment": {"source": "shaders/compose.hlsl", "entry": "ps_main"}
                },
                "inputs": {
                    "scene": {
                        "source": "gbuffer.color",
                        "type": "image2d<scene_color>",
                        "binding": {"class": "sampled_image", "visibility": ["fragment"]}
                    }
                },
                "outputs": {
                    "frame": {
                        "type": "image2d<present_color>",
                        "extent": "swapchain",
                        "lifetime": "external",
                        "binding": {
                            "class": "color_attachment",
                            "location": 0,
                            "load": "discard",
                            "store": "store"
                        }
                    }
                }
            })json",
        },
        {
            "nodes/dead.json",
            R"json({
                "id": "dead",
                "kind": "compute",
                "program": {
                    "compute": {"source": "shaders/dead.hlsl", "entry": "main"}
                },
                "inputs": {
                    "instances": {
                        "source": "builtin.scene.instances",
                        "type": "storage_buffer<InstanceRecord>"
                    }
                },
                "outputs": {
                    "unused": {"type": "storage_buffer<uint>"}
                }
            })json",
        },
    };
}

std::vector<R5RenderGraphBuiltin> builtins()
{
    return {
        {"builtin.scene.instances", "storage_buffer<InstanceRecord>"},
        {"builtin.frame.viewIndex", "uint"},
        {"builtin.geometry.vertices", "storage_buffer<PulledVertexData>"},
        {"builtin.bindless.sampledImages", "sampled_image_array"},
    };
}

MemoryGraphVfs graph_vfs()
{
    MemoryGraphVfs vfs;
    const R5RenderGraphSourceDocument root = root_document();
    vfs.files.emplace(root.path, root.contents);
    for (const R5RenderGraphSourceDocument& node : node_documents())
        vfs.files.emplace(node.path, node.contents);
    return vfs;
}

// Each of the last two nodes draws on one image and samples the other one, so only one of
// them can be in the pass that drew its image first. Between both, compute work waits.
bool moves_nodes_together_without_changing_the_result()
{
    const auto attachment = [](std::string name, std::string source) {
        R5RenderGraphBinding binding;
        binding.resource_class = "color_attachment";
        return R5RenderGraphInput{std::move(name), std::move(source), "image2d<scene_color>",
            "read_write", std::move(binding)};
    };
    const auto sampled = [](std::string source) {
        R5RenderGraphBinding binding;
        binding.resource_class = "sampled_image";
        return R5RenderGraphInput{source, source, "image2d<scene_color>", "read", std::move(binding)};
    };
    const auto node = [](std::string id, std::vector<R5RenderGraphInput> inputs,
                          std::string output = {}, std::string type = "image2d<scene_color>") {
        R5RenderGraphNode result;
        result.id = std::move(id);
        result.inputs = std::move(inputs);
        if (!output.empty())
        {
            R5RenderGraphBinding binding;
            binding.resource_class = "color_attachment";
            result.outputs.push_back({std::move(output), std::move(type), {}, {}, std::move(binding)});
        }
        return result;
    };
    R5RenderGraphNode count = node("count", {sampled("sky.color")});
    count.kind = R5RenderGraphNodeKind::Compute;
    count.outputs.push_back({"result", "storage_buffer<uint>", {}, {}, {}});
    R5RenderGraphNode compose = node("compose", {sampled("sky.color"), sampled("land.color")},
        "frame", std::string(R5PresentFrameType));
    compose.inputs.push_back({"count", "count.result", "storage_buffer<uint>", "read", {}});
    R5RenderGraphDescription description;
    description.name = "groups";
    description.nodes = {node("sky", {}, "color"), std::move(count), node("land", {}, "color"),
        node("sky_glow", {attachment("color", "sky.color"), sampled("land.color")}),
        node("land_glow", {attachment("color", "land.color"), sampled("sky.color")}),
        std::move(compose)};
    description.outputs = {{"frame", "compose.frame", std::string(R5PresentFrameType)}};
    R5CompiledRenderGraph compiled;
    std::string diagnostics;
    if (!expect(compile_r5_render_graph(description, {}, compiled, diagnostics), "the graph must compile"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    std::string order;
    const std::vector<R5RenderGraphNodeGroup> groups = r5_render_graph_groups(description, compiled);
    for (std::size_t index = 0; index != groups.size(); ++index)
    {
        if (index != 0)
            order += groups[index].batch != groups[index - 1].batch ? " / " :
                groups[index].pass != groups[index - 1].pass ? ", " : "+";
        order += compiled.nodes[index].id;
    }
    // The compute node reads the sky before the glow, so that cannot join the first pass.
    if (order != "sky, land / count / sky_glow / land_glow / compose")
    {
        std::cerr << order << '\n';
        return expect(false, "nodes must keep their dependencies when they move together");
    }
    description.barriers = R5RenderGraphBarriers::Separate;
    return expect(compile_r5_render_graph(description, {}, compiled, diagnostics) &&
            r5_render_graph_groups(description, compiled).back().batch + 1 == compiled.nodes.size(),
        "without batches, each node must be alone");
}

bool reads_how_nodes_wait_for_each_other()
{
    const auto parse = [](std::string_view barriers, R5RenderGraphDescription& description) {
        R5RenderGraphSourceDocument root = root_document();
        root.contents.insert(root.contents.find('{') + 1, "\"barriers\": \"" + std::string(barriers) + "\",");
        std::string diagnostics;
        return parse_r5_render_graph_root(root, description, diagnostics);
    };
    R5RenderGraphDescription description;
    return expect(parse("flush", description) &&
            description.barriers == R5RenderGraphBarriers::Flush && !parse("none", description),
        "a graph must be able to choose its barriers, but only known ones");
}

bool parses_and_compiles_a_typed_modular_graph()
{
    R5RenderGraphDescription description;
    std::string diagnostics;
    if (!expect(parse_r5_render_graph(root_document(), node_documents(), description, diagnostics),
                "the modular graph must parse"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    if (!expect(description.nodes.size() == 4U, "every listed node document must be retained") ||
        !expect(description.nodes[2].id == "gbuffer",
                "nodeFiles order must define deterministic description order") ||
        !expect(description.nodes[2].outputs[0].binding.has_value(),
                "resource binding metadata must survive parsing") ||
        !expect(description.nodes[2].outputs[0].binding->location == 0U,
                "attachment locations must survive parsing") ||
        !expect(description.nodes[2].inputs[1].binding->descriptor_count == 4096U,
                "fixed descriptor-table counts must survive parsing") ||
        !expect(description.nodes[2].pipeline->front_face == "clockwise",
                "front-face winding must survive parsing") ||
        !expect(description.nodes[2].pipeline->depth_write == true,
                "dynamic pipeline state must survive parsing"))
    {
        return false;
    }

    R5CompiledRenderGraph compiled;
    if (!expect(compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                "the typed graph must compile"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    return expect(compiled.nodes.size() == 3U,
                  "nodes unreachable from graph outputs must be culled") &&
           expect(compiled.nodes[0].id == "cull" && compiled.nodes[1].id == "gbuffer" &&
                      compiled.nodes[2].id == "compose",
                  "compiled nodes must be dependency ordered") &&
           expect(compiled.nodes[0].dependencies.empty() &&
                      compiled.nodes[1].dependencies == std::vector<std::size_t>{0U} &&
                      compiled.nodes[2].dependencies == std::vector<std::size_t>{1U},
                  "compiled dependency indices must reference earlier live nodes") &&
           expect(compiled.frame_source == "compose.frame" &&
                      compiled.frame_type == R5PresentFrameType,
                  "the compiled graph must publish its mandatory frame output");
}

bool rejects_invalid_modular_documents_transactionally()
{
    R5RenderGraphDescription description;
    description.name = "unchanged";
    std::string diagnostics;
    auto documents = node_documents();
    documents[0].contents = R"json({"id":"cull","id":"duplicate"})json";
    if (!expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                "duplicate JSON keys must be rejected") ||
        !expect(diagnostics.find("duplicate JSON object key") != std::string::npos,
                "JSON diagnostics must identify the duplicate key") ||
        !expect(description.name == "unchanged",
                "failed parsing must not replace the active graph description"))
    {
        return false;
    }

    documents = node_documents();
    documents[2].contents = R"json({
      "id": "compose",
      "kind": "graphics",
      "program": {"vertex": "not-an-object"},
      "outputs": {"frame": {"type": "image2d<present_color>"}}
  })json";
    if (!expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                "mis-shaped shader stage declarations must be rejected") ||
        !expect(diagnostics.find("program stage must be an object") != std::string::npos,
                "schema errors must always provide a useful diagnostic"))
    {
        return false;
    }

    documents = node_documents();
    const std::string descriptor_count = "\"count\": 4096";
    documents[1].contents.replace(documents[1].contents.find(descriptor_count),
                                  descriptor_count.size(), "\"count\": 0");
    if (!expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                "zero-sized descriptor tables must be rejected") ||
        !expect(diagnostics.find("positive unsigned integer") != std::string::npos,
                "descriptor-count diagnostics must explain the valid range"))
    {
        return false;
    }

    documents = node_documents();
    const std::string cull_id = "\"id\": \"cull\"";
    documents[0].contents.replace(documents[0].contents.find(cull_id), cull_id.size(),
                                  "\"id\": \"compose\"");
    if (!expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                "duplicate node IDs must be rejected") ||
        !expect(diagnostics.find("duplicate node id 'compose'") != std::string::npos,
                "duplicate-node diagnostics must identify the shared ID"))
    {
        return false;
    }

    documents = node_documents();
    documents.pop_back();
    if (!expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                "a partial modular document set must be rejected") ||
        !expect(diagnostics.find("does not match") != std::string::npos,
                "document-set diagnostics must identify the mismatch"))
    {
        return false;
    }

    documents = node_documents();
    documents.back().path = "nodes/unlisted.json";
    return expect(!parse_r5_render_graph(root_document(), documents, description, diagnostics),
                  "unlisted node files must not replace listed files") &&
           expect(diagnostics.find("listed node file 'nodes/dead.json' was not provided") !=
                      std::string::npos,
                  "file-reconciliation diagnostics must identify the missing "
                  "listed file");
}

bool rejects_missing_and_mistyped_sources_transactionally()
{
    R5RenderGraphDescription description;
    std::string diagnostics;
    if (!parse_r5_render_graph(root_document(), node_documents(), description, diagnostics))
        return expect(false, "the shared graph fixture must parse");

    R5CompiledRenderGraph compiled;
    compiled.name = "unchanged";
    description.nodes[0].inputs[0].source = "missing.output";
    if (!expect(!compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                "missing shader-resource sources must be rejected") ||
        !expect(diagnostics.find("does not exist") != std::string::npos,
                "missing-source diagnostics must identify the failure") ||
        !expect(compiled.name == "unchanged",
                "failed compilation must not replace the active compiled graph"))
    {
        return false;
    }

    if (!parse_r5_render_graph(root_document(), node_documents(), description, diagnostics))
        return expect(false, "the shared graph fixture must parse again");
    description.nodes[0].inputs[0].type = "image2d<wrong_semantic>";
    return expect(!compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                  "mistyped shader-resource edges must be rejected") &&
           expect(diagnostics.find("provides 'image2d<scene_color>'") != std::string::npos,
                  "type diagnostics must report the producer type");
}

bool rejects_cycles_and_invalid_frame_contracts()
{
    R5RenderGraphDescription description;
    std::string diagnostics;
    if (!parse_r5_render_graph(root_document(), node_documents(), description, diagnostics))
        return expect(false, "the shared graph fixture must parse");

    R5RenderGraphInput cycle;
    cycle.name = "cycle";
    cycle.source = "compose.frame";
    cycle.type = "image2d<present_color>";
    description.nodes[3].inputs.push_back(cycle);
    R5CompiledRenderGraph compiled;
    if (!expect(!compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                "dependency cycles must be rejected") ||
        !expect(diagnostics.find("cycle") != std::string::npos,
                "cycle diagnostics must identify the failure"))
    {
        return false;
    }

    if (!parse_r5_render_graph(root_document(), node_documents(), description, diagnostics))
        return expect(false, "the shared graph fixture must parse again");
    description.outputs.clear();
    if (!expect(!compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                "graphs without outputs.frame must be rejected") ||
        !expect(diagnostics.find("missing required root output 'frame'") != std::string::npos,
                "missing-frame diagnostics must identify the contract"))
    {
        return false;
    }

    if (!parse_r5_render_graph(root_document(), node_documents(), description, diagnostics))
        return expect(false, "the shared graph fixture must parse a third time");
    description.outputs[0].type = "image2d<scene_color>";
    return expect(!compile_r5_render_graph(description, builtins(), compiled, diagnostics),
                  "the frame output must use the presentation semantic") &&
           expect(diagnostics.find("Root frame output must use type") != std::string::npos,
                  "invalid-frame diagnostics must identify the required type");
}

bool stages_and_publishes_vfs_graphs_at_an_explicit_boundary()
{
    MemoryGraphVfs vfs = graph_vfs();
    R5RenderGraphRuntime runtime(MemoryGraphVfs::read, &vfs, builtins());
    std::string diagnostics;
    if (!expect(runtime.stage_reload("graphs/game.json", diagnostics),
                "a complete VFS graph must stage") ||
        !expect(runtime.active() == nullptr, "staging must not mutate the active graph") ||
        !expect(runtime.pending() && runtime.pending()->compiled.nodes.size() == 3U,
                "staging must retain a completely compiled candidate") ||
        !expect(runtime.pending()->shader_contracts.size() == 3U &&
                    runtime.pending()->shader_contracts[0].node_id == "cull" &&
                    runtime.pending()->shader_contracts[1].node_id == "gbuffer" &&
                    runtime.pending()->shader_contracts[2].node_id == "compose",
                "the candidate must own contracts for every live shader node") ||
        !expect(vfs.requests == std::vector<std::string>{"graphs/game.json", "nodes/compose.json",
                                                         "nodes/dead.json", "nodes/gbuffer.json",
                                                         "nodes/cull.json"},
                "the loader must read nodes in root-declared order"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }

    return expect(runtime.publish_pending_at_frame_boundary(),
                  "an explicit boundary must publish the staged graph") &&
           expect(runtime.pending() == nullptr && runtime.active(),
                  "publication must atomically consume the pending graph") &&
           expect(runtime.active()->generation == 1U &&
                      runtime.active()->description.name == "game",
                  "the first published graph must receive generation one") &&
           expect(!runtime.publish_pending_at_frame_boundary(),
                  "a boundary without a pending graph must be a no-op");
}

bool a_kept_graph_comes_back_without_its_files()
{
    MemoryGraphVfs vfs = graph_vfs();
    vfs.files["graphs/menu.json"] = vfs.files.at("graphs/game.json");
    R5RenderGraphRuntime runtime(MemoryGraphVfs::read, &vfs, builtins());
    std::string diagnostics;
    bool backend = true;
    const auto publish = [](void* context, std::string&) { return *static_cast<bool*>(context); };
    const auto change = [](void* context) { return *static_cast<bool*>(context); };
    const auto stage = [&](const char* path) { return runtime.stage_reload(path, diagnostics); };
    if (!expect(stage("graphs/menu.json") && runtime.publish_pending_at_frame_boundary(), "the menu must publish") ||
        !expect(!runtime.switch_to_kept("graphs/menu.json", change, &backend), "nothing is kept yet"))
        return false;

    backend = false;
    if (!expect(stage("graphs/game.json") &&
                !runtime.publish_pending_and_keep_active(diagnostics, publish, &backend) &&
                runtime.active() && runtime.active()->root_path == "graphs/menu.json",
            "a refused graph must leave the active one"))
        return false;
    backend = true;
    if (!expect(runtime.publish_pending_and_keep_active(diagnostics, publish, &backend), "the game must publish"))
        return false;

    vfs.files.clear();
    backend = false;
    if (!expect(!runtime.switch_to_kept("graphs/menu.json", change, &backend) &&
                runtime.active()->root_path == "graphs/game.json", "the backend must be able to refuse"))
        return false;
    backend = true;
    for (const char* path : {"graphs/menu.json", "graphs/game.json", "graphs/menu.json"})
    {
        if (!expect(runtime.switch_to_kept(path, change, &backend) && runtime.active()->root_path == path,
                "each graph must come back"))
            return false;
    }
    runtime.forget_kept();
    if (!expect(!runtime.switch_to_kept("graphs/game.json", change, &backend), "a forgotten graph came back"))
        return false;

    vfs = graph_vfs();
    return expect(stage("graphs/game.json") &&
                runtime.publish_pending_and_keep_active(diagnostics, publish, &backend) &&
                stage("graphs/game.json") && runtime.publish_pending_at_frame_boundary() &&
                !runtime.switch_to_kept("graphs/menu.json", change, &backend),
        "a reload must also make the kept graph again");
}

bool preserves_good_reload_state_after_candidate_failures()
{
    MemoryGraphVfs vfs = graph_vfs();
    R5RenderGraphRuntime runtime(MemoryGraphVfs::read, &vfs, builtins());
    std::string diagnostics;
    if (!runtime.stage_reload("graphs/game.json", diagnostics) ||
        !runtime.publish_pending_at_frame_boundary())
        return expect(false, "the shared VFS graph must publish");

    std::string& root = vfs.files.at("graphs/game.json");
    const std::string original_name = "\"name\": \"game\"";
    root.replace(root.find(original_name), original_name.size(), "\"name\": \"game-reloaded\"");
    if (!expect(runtime.stage_reload("graphs/game.json", diagnostics),
                "a second valid graph must stage") ||
        !expect(runtime.active()->description.name == "game" &&
                    runtime.pending()->description.name == "game-reloaded",
                "the old active graph must remain visible before publication"))
    {
        return false;
    }

    vfs.files.at("nodes/compose.json") = "{ invalid JSON";
    if (!expect(!runtime.stage_reload("graphs/game.json", diagnostics),
                "malformed reload candidates must be rejected") ||
        !expect(diagnostics.find("nodes/compose.json") != std::string::npos,
                "parse diagnostics must retain the failing VFS identity") ||
        !expect(runtime.active()->description.name == "game" &&
                    runtime.pending()->description.name == "game-reloaded",
                "failed staging must preserve active and already-pending good state") ||
        !expect(runtime.publish_pending_at_frame_boundary(),
                "the preserved valid candidate must still publish") ||
        !expect(runtime.active()->generation == 2U &&
                    runtime.active()->description.name == "game-reloaded",
                "the replacement graph must publish as the next generation"))
    {
        return false;
    }

    vfs = graph_vfs();
    vfs.files.erase("nodes/gbuffer.json");
    if (!expect(!runtime.stage_reload("graphs/game.json", diagnostics),
                "missing modular files must reject a reload") ||
        !expect(diagnostics.find("nodes/gbuffer.json") != std::string::npos,
                "load diagnostics must name the missing VFS identity") ||
        !expect(runtime.active()->generation == 2U && runtime.pending() == nullptr,
                "missing-file failure must preserve the last published graph"))
    {
        return false;
    }

    vfs = graph_vfs();
    std::string& compose = vfs.files.at("nodes/compose.json");
    const std::string expected_type = "\"type\": \"image2d<scene_color>\"";
    compose.replace(compose.find(expected_type), expected_type.size(),
                    "\"type\": \"image2d<wrong_semantic>\"");
    if (!expect(!runtime.stage_reload("graphs/game.json", diagnostics),
                "semantic compile failures must reject a reload") ||
        !expect(diagnostics.find("wrong_semantic") != std::string::npos,
                "compile diagnostics must explain the incompatible contract") ||
        !expect(runtime.active()->generation == 2U && runtime.pending() == nullptr,
                "compile failure must preserve the last published graph"))
    {
        return false;
    }

    vfs = graph_vfs();
    std::string& contract_source = vfs.files.at("nodes/compose.json");
    const std::string sampled_class = "\"class\": \"sampled_image\"";
    contract_source.replace(contract_source.find(sampled_class), sampled_class.size(),
                            "\"class\": \"unsupported_resource\"");
    if (!expect(!runtime.stage_reload("graphs/game.json", diagnostics),
                "shader-contract failures must reject the complete reload") ||
        !expect(diagnostics.find("unsupported_resource") != std::string::npos,
                "contract diagnostics must retain the invalid JSON class") ||
        !expect(runtime.active()->generation == 2U && runtime.pending() == nullptr,
                "contract failure must preserve the last published graph"))
    {
        return false;
    }

    const std::size_t request_count = vfs.requests.size();
    return expect(!runtime.stage_reload("../graphs/game.json", diagnostics),
                  "graph identities must remain inside the VFS shader namespace") &&
           expect(diagnostics.find("safe VFS-relative identity") != std::string::npos,
                  "unsafe-path diagnostics must explain the path contract") &&
           expect(vfs.requests.size() == request_count,
                  "unsafe paths must be rejected before invoking the VFS reader") &&
           expect(runtime.active()->generation == 2U,
                  "unsafe-path failure must preserve the active graph");
}

bool orders_in_place_writers_after_earlier_readers()
{
    const auto node = [](std::string id, std::string source, std::string access,
                          std::string output) {
        R5RenderGraphNode result;
        result.id = id;
        result.source_path = "nodes/" + id + ".json";
        if (!source.empty())
            result.inputs.push_back({"scene", source, "image2d<scene_color>", access, {}});
        if (!output.empty())
            result.outputs.push_back({output, "image2d<scene_color>", "frame", "transient", {}});
        return result;
    };
    R5RenderGraphDescription description;
    description.name = "in_place";
    description.nodes = {
        node("scene", "", "", "color"),
        node("unused_reader", "scene.color", "read", "copy"),
        // Sorts after the writer, so only the replaced contents order the two.
        node("z_reader", "scene.color", "read", "copy"),
        node("first_writer", "scene.color", "read_write", ""),
        node("second_writer", "scene.color", "read_write", ""),
        node("compose", "scene.color", "read", ""),
    };
    R5RenderGraphNode& compose = description.nodes.back();
    compose.inputs.push_back({"before", "z_reader.copy", "image2d<scene_color>", "read", {}});
    compose.outputs.push_back(
        {"frame", std::string(R5PresentFrameType), "swapchain", "external", {}});
    description.outputs = {{"frame", "compose.frame", std::string(R5PresentFrameType)}};

    R5CompiledRenderGraph compiled;
    std::string diagnostics;
    if (!expect(compile_r5_render_graph(description, {}, compiled, diagnostics),
                "a graph with in-place writers must compile"))
    {
        std::cerr << diagnostics << '\n';
        return false;
    }
    std::vector<std::string> order;
    for (const R5CompiledRenderGraphNode& compiled_node : compiled.nodes)
        order.push_back(compiled_node.id);
    if (!expect(order == std::vector<std::string>{"scene", "z_reader", "first_writer",
                             "second_writer", "compose"},
                "in-place writers must run in listed order, after the readers of the replaced "
                "contents, and must not keep an unused reader alive"))
    {
        return false;
    }

    // The reader needs a result of the node that replaces what it reads.
    description.nodes[3].outputs.push_back(
        {"mask", "image2d<scene_color>", "frame", "transient", {}});
    description.nodes[2].inputs.push_back(
        {"mask", "first_writer.mask", "image2d<scene_color>", "read", {}});
    return expect(!compile_r5_render_graph(description, {}, compiled, diagnostics) &&
                      diagnostics.find("cycle") != std::string::npos,
                  "a reader of replaced contents that depends on the writer must be rejected");
}
} // namespace r5_render_graph_tests

int R5RenderGraphTests(int, char**)
{
    using namespace r5_render_graph_tests;

    const bool ok = reads_how_nodes_wait_for_each_other() &&
                        moves_nodes_together_without_changing_the_result() &&
                        parses_and_compiles_a_typed_modular_graph() &&
                    rejects_invalid_modular_documents_transactionally() &&
                    rejects_missing_and_mistyped_sources_transactionally() &&
                    rejects_cycles_and_invalid_frame_contracts() &&
                    orders_in_place_writers_after_earlier_readers() &&
                    stages_and_publishes_vfs_graphs_at_an_explicit_boundary() &&
                    a_kept_graph_comes_back_without_its_files() &&
                    preserves_good_reload_state_after_candidate_failures();
    return ok ? 0 : 1;
}
