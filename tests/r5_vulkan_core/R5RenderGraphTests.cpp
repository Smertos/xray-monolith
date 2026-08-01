#include "R5RenderGraph.h"

#include <iostream>
#include <string>
#include <vector>

namespace
{
using namespace xray::render::r5;

bool expect(bool condition, const char* message)
{
    if (!condition)
        std::cerr << "FAIL: " << message << '\n';
    return condition;
}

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
                    "draws": {"type": "draw_stream<opaque>"}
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
                        "binding": {"class": "sampled_image_array", "visibility": ["fragment"]}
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
} // namespace

int main()
{
    const bool ok = parses_and_compiles_a_typed_modular_graph() &&
                    rejects_invalid_modular_documents_transactionally() &&
                    rejects_missing_and_mistyped_sources_transactionally() &&
                    rejects_cycles_and_invalid_frame_contracts();
    return ok ? 0 : 1;
}
