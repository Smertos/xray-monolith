// Runs VulkanCore on a real driver through a headless surface. A software
// driver such as lavapipe is sufficient. Exits with 77 (skipped) when the
// machine cannot provide a device that the core accepts.
//
// Every run writes its diagnostics to r5_vulkan_device_<pid>.log in the working
// directory and removes the file only on success. A failure or crash leaves it.
#include "R5OrderedDraws.h"
#include "R5RenderGraphRuntime.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5RenderGraphVulkanLayout.h"
#include "R5VulkanCore.h"

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using namespace xray::render::r5;

constexpr int SkippedExitCode = 77;
constexpr FrameWindowState Window = {{320, 180}, false};
constexpr FrameWindowState ResizedWindow = {{200, 120}, false};

// Shared by every test of the process; the core also reports from its worker.
struct RunLog
{
    void write(const std::string& line)
    {
        const std::lock_guard lock(mutex);
        file << std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count() << " ms " << line << std::endl;
    }
    void remove()
    {
        file.close();
        std::filesystem::remove(path);
    }
    std::string path = "r5_vulkan_device_" + std::to_string(getpid()) + ".log";
    std::ofstream file{path};
    std::mutex mutex;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
} Log;

[[noreturn]] void Fail(const std::string& message)
{
    Log.write("FAIL: " + message);
    std::cerr << std::ifstream(Log.path).rdbuf() << "Log kept in "
        << std::filesystem::absolute(Log.path).string() << std::endl;
    // Not exit(): the worker of the failed core is still running.
    std::_Exit(EXIT_FAILURE);
}

void Require(bool condition, const std::string& message)
{
    if (!condition)
        Fail(message);
}

// Makes the driver report an error for image views while an upload runs.
struct ImageViewFault
{
    static inline std::atomic<VkResult> result = VK_SUCCESS;
    static inline std::atomic<int> hits = 0;
    static inline PFN_vkCreateImageView create_image_view = nullptr;
    static inline PFN_vkGetInstanceProcAddr get_instance_proc_addr = nullptr;
    static inline PFN_vkGetDeviceProcAddr get_device_proc_addr = nullptr;

    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device,
        const VkImageViewCreateInfo* info, const VkAllocationCallbacks* allocator,
        VkImageView* view)
    {
        const VkResult injected = result.load();
        if (injected == VK_SUCCESS)
            return create_image_view(device, info, allocator, view);
        ++hits;
        return injected;
    }
    static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL device_proc(
        VkDevice device, const char* name)
    {
        const PFN_vkVoidFunction function = get_device_proc_addr(device, name);
        if (std::strcmp(name, "vkCreateImageView") != 0)
            return function;
        create_image_view = reinterpret_cast<PFN_vkCreateImageView>(function);
        return reinterpret_cast<PFN_vkVoidFunction>(create);
    }
    static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL instance_proc(
        VkInstance instance, const char* name)
    {
        const PFN_vkVoidFunction function = get_instance_proc_addr(instance, name);
        if (std::strcmp(name, "vkCreateImageView") == 0 && function)
        {
            create_image_view = reinterpret_cast<PFN_vkCreateImageView>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(create);
        }
        if (std::strcmp(name, "vkGetDeviceProcAddr") == 0 && function)
        {
            get_device_proc_addr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(device_proc);
        }
        return function;
    }
};

void RequireStatus(Status actual, Status expected, const std::string& message)
{
    static constexpr const char* names[] = {
        "Success", "Skipped", "SwapchainRecreated", "Fatal"};
    Require(actual == expected, message + ": got " +
        names[static_cast<std::size_t>(actual)] + ", expected " +
        names[static_cast<std::size_t>(expected)]);
}

class HeadlessSurfaceProvider final : public VulkanSurfaceProvider
{
public:
    PFN_vkGetInstanceProcAddr get_instance_proc_addr() noexcept override
    {
        static void* const loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
        ImageViewFault::get_instance_proc_addr = loader ?
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(
                dlsym(loader, "vkGetInstanceProcAddr")) : nullptr;
        return ImageViewFault::get_instance_proc_addr ?
            ImageViewFault::instance_proc : nullptr;
    }
    bool required_instance_extensions(std::vector<const char*>& extensions) noexcept override
    {
        extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
        return true;
    }
    bool create_surface(VkInstance instance, VkSurfaceKHR& surface) noexcept override
    {
        const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
            get_instance_proc_addr()(instance, "vkCreateHeadlessSurfaceEXT"));
        const VkHeadlessSurfaceCreateInfoEXT info = {
            .sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
        return create && create(instance, &info, nullptr, &surface) == VK_SUCCESS;
    }
    void destroy_surface(VkInstance instance, VkSurfaceKHR surface) noexcept override
    {
        const auto destroy = reinterpret_cast<PFN_vkDestroySurfaceKHR>(
            get_instance_proc_addr()(instance, "vkDestroySurfaceKHR"));
        destroy(instance, surface, nullptr);
    }
    const char* error_string() const noexcept override
    {
        return "headless Vulkan surface is unavailable";
    }
};

// Graph-only frames never bind the legacy R4 pipelines, but initialization
// still creates them from shader sources that ship only with the game. An empty
// entry point satisfies pipeline creation.
class EmptyLegacyPrograms final : public R5ShaderProgramProvider
{
public:
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string&) override
    {
        const bool fragment = program.stage == R5ShaderStage::Fragment;
        std::vector<std::uint32_t> words = {
            0x07230203, 0x00010300, 0, 5, 0,
            2 << 16 | 17, 1,                                      // Capability Shader
            3 << 16 | 14, 0, 1,                                   // Logical GLSL450
            5 << 16 | 15, fragment ? 4u : 0u, 1, 0x6e69616d, 0};  // EntryPoint "main"
        if (fragment)
            words.insert(words.end(), {3 << 16 | 16, 1, 7});      // OriginUpperLeft
        words.insert(words.end(), {
            2 << 16 | 19, 2,                                      // void
            3 << 16 | 33, 3, 2,                                   // void()
            5 << 16 | 54, 2, 1, 0, 3, 2 << 16 | 248, 4,           // function, label
            1 << 16 | 253, 1 << 16 | 56});                        // return, end
        const auto bytes = std::as_bytes(std::span(words));
        spirv.assign(bytes.begin(), bytes.end());
        return true;
    }
};

struct DiagnosticLog
{
    static void record(const Diagnostic& diagnostic, void* user) noexcept
    {
        auto& log = *static_cast<DiagnosticLog*>(user);
        const std::lock_guard lock(log.mutex);
        log.entries.push_back(std::string(diagnostic.operation) + ": " + diagnostic.message);
        static constexpr const char* severities[] = {"info", "warning", "error"};
        Log.write(std::string(severities[static_cast<std::size_t>(diagnostic.severity)]) +
            " " + log.entries.back() + " (" + std::to_string(diagnostic.result) + ")");
    }
    std::size_t count(std::string_view operation)
    {
        const std::lock_guard lock(mutex);
        return static_cast<std::size_t>(std::ranges::count_if(entries,
            [operation](const std::string& entry) { return entry.starts_with(operation); }));
    }
    std::mutex mutex;
    std::vector<std::string> entries;
};

// A minimal graph around one blended pass: fill color and depth, blend the
// ordered draws in place, copy the result to the screen.
const std::unordered_map<std::string_view, std::string_view> OrderedBlendFiles = {
    {"tests/ordered.json", R"json({
        "name": "ordered_blend",
        "nodeFiles": ["tests/fill.json", "tests/blend.json", "tests/show.json"],
        "outputs": {"frame": {"source": "show.frame", "type": "image2d<present_color>"}}
    })json"},
    {"tests/fill.json", R"json({
        "id": "fill", "kind": "graphics",
        "program": {
            "vertex": {"source": "tests/ordered.hlsl", "entry": "vs_fullscreen"},
            "fragment": {"source": "tests/ordered.hlsl", "entry": "ps_fill"}
        },
        "outputs": {
            "color": {"type": "image2d<scene_color>", "extent": "frame", "binding": {"class": "color_attachment", "location": 0, "load": "discard", "store": "store"}},
            "depth": {"type": "image2d<depth>", "extent": "frame", "binding": {"class": "depth_attachment", "load": "clear", "store": "store"}}
        },
        "pipeline": {"topology": "triangle_list", "cull": "none", "depthTest": "less_equal", "depthWrite": true, "blend": false}
    })json"},
    {"tests/blend.json", R"json({
        "id": "blend", "kind": "graphics",
        "program": {
            "vertex": {"source": "tests/ordered.hlsl", "entry": "vs_draw"},
            "fragment": {"source": "tests/ordered.hlsl", "entry": "ps_draw"}
        },
        "work": {"source": "builtin.draw_stream.ordered", "type": "draw_stream<ordered>", "operation": "draw_ordered"},
        "inputs": {
            "color": {"source": "fill.color", "type": "image2d<scene_color>", "access": "read_write", "binding": {"class": "color_attachment", "location": 0, "load": "load", "store": "store"}},
            "depth": {"source": "fill.depth", "type": "image2d<depth>", "binding": {"class": "depth_attachment", "load": "load", "store": "store"}},
            "depthTexture": {"source": "fill.depth", "type": "image2d<depth>", "binding": {"class": "sampled_image", "visibility": ["fragment"]}},
            "draws": {"source": "builtin.scene.draws", "type": "storage_buffer<R5DrawRecord>", "binding": {"class": "storage_buffer", "visibility": ["vertex"]}},
            "dynamicGeometries": {"source": "builtin.scene.dynamicGeometries", "type": "storage_buffer<R5GeometryRecord>", "binding": {"class": "storage_buffer", "visibility": ["vertex"]}},
            "dynamicIndexData": {"source": "builtin.scene.dynamicIndexData", "type": "byte_address_buffer", "binding": {"class": "storage_buffer", "visibility": ["vertex"]}},
            "dynamicVertexData": {"source": "builtin.scene.dynamicVertexData", "type": "byte_address_buffer", "binding": {"class": "storage_buffer", "visibility": ["vertex"]}}
        },
        "outputs": {},
        "pipeline": {"topology": "triangle_list", "cull": "none", "depthTest": "less_equal", "depthWrite": false, "blend": true, "blendMode": "dual_source"}
    })json"},
    {"tests/show.json", R"json({
        "id": "show", "kind": "graphics",
        "program": {
            "vertex": {"source": "tests/ordered.hlsl", "entry": "vs_fullscreen"},
            "fragment": {"source": "tests/ordered.hlsl", "entry": "ps_show"}
        },
        "inputs": {
            "sceneColor": {"source": "fill.color", "type": "image2d<scene_color>", "binding": {"class": "sampled_image", "visibility": ["fragment"]}}
        },
        "outputs": {
            "frame": {"type": "image2d<present_color>", "extent": "swapchain", "lifetime": "external", "binding": {"class": "color_attachment", "location": 0, "load": "discard", "store": "store"}}
        },
        "pipeline": {"topology": "triangle_list", "cull": "none", "depthTest": "disabled", "depthWrite": false, "blend": false}
    })json"},
    {"tests/ordered.hlsl", R"hlsl(
#include "common/abi_types.hlsl"
#include "common/vertex_pulling.hlsl"

struct Fullscreen { float4 position : SV_Position; };

Fullscreen vs_fullscreen(uint vertex : SV_VertexID)
{
    Fullscreen output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
    return output;
}

#ifdef XRAY_R5_COLOR_OUTPUT_color
#ifndef XRAY_R5_BINDING_draws
struct Fill
{
    XRAY_R5_COLOR_OUTPUT_color float4 color : SV_Target0;
    float depth : SV_Depth;
};

// A wall at depth 0.5 in the left half, open space in the right half.
Fill ps_fill(Fullscreen input)
{
    Fill output;
    output.color = float4(0.25, 0.25, 0.25, 1.0);
    output.depth = input.position.x < 160.0 ? 0.5 : 1.0;
    return output;
}
#else
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_dynamicGeometries StructuredBuffer<R5GeometryRecord> dynamicGeometries;
XRAY_R5_BINDING_dynamicIndexData ByteAddressBuffer dynamicIndexData;
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;

struct Draw
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    nointerpolation uint multiply : TEXCOORD0;
};

Draw vs_draw(uint vertex : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    R5DrawRecord draw = draws[drawIndex];
    R5GeometryRecord geometry = dynamicGeometries[draw.geometryIndex];
    uint index = r5_pull_index(dynamicIndexData, geometry, draw, vertex);
    uint color = dynamicVertexData.Load(r5_vertex_address(geometry, index, geometry.normalOffsetBytes));
    Draw output;
    output.position = float4(r5_pull_position(dynamicVertexData, geometry, index), 1.0);
    output.color = float4((color >> 16u) & 255u, (color >> 8u) & 255u, color & 255u, color >> 24u) / 255.0;
    output.multiply = draw.flags & 0x100u;
    return output;
}

struct Blend
{
    XRAY_R5_COLOR_OUTPUT_color float4 color : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_color float4 factor : SV_Target1;
};

// Draws fade out where the sampled depth shows no wall behind them.
Blend ps_draw(Draw input)
{
    float alpha = input.color.a *
        (depthTexture.Load(int3(input.position.xy, 0)) < 1.0 ? 1.0 : 0.5);
    Blend output;
    output.color = float4(input.multiply ? 0.0 : input.color.rgb * alpha, 0.0);
    output.factor = input.multiply ? input.color : 1.0 - alpha;
    return output;
}
#endif
#endif

#ifdef XRAY_R5_COLOR_OUTPUT_frame
XRAY_R5_BINDING_sceneColor Texture2D<float4> sceneColor;
struct Show { XRAY_R5_COLOR_OUTPUT_frame float4 frame : SV_Target0; };
Show ps_show(Fullscreen input)
{
    Show output;
    output.frame = sceneColor.Load(int3(input.position.xy, 0));
    return output;
}
#endif
)hlsl"},
};

bool ReadShaderFile(void* context, std::string_view path, std::vector<std::byte>& bytes)
{
    if (const auto file = OrderedBlendFiles.find(path); file != OrderedBlendFiles.end())
    {
        const auto contents = std::as_bytes(std::span(file->second));
        bytes.assign(contents.begin(), contents.end());
        return true;
    }
    const auto& root = *static_cast<const std::filesystem::path*>(context);
    std::ifstream input(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!input)
        return false;
    bytes.resize(static_cast<std::size_t>(input.tellg()));
    input.seekg(0);
    return bytes.empty() || input.read(reinterpret_cast<char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size())).good();
}

constexpr const char* GameplayGraph = "r5/rendergraphs/gameplay.json";

// Compiles each graph once and shares it between the tests.
const R5LoadedRenderGraph& LoadGraph(const char* path)
{
    static std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    static R5RenderGraphShaderCompiler compiler(ReadShaderFile, &root);
    static std::map<std::string, R5RenderGraphRuntime> runtimes;
    R5RenderGraphRuntime& runtime = runtimes.try_emplace(path, ReadShaderFile, &root,
        std::vector<R5RenderGraphBuiltin>{{"builtin.draw_stream.ui", "draw_stream<ui>"},
            {"builtin.draw_stream.ordered", "draw_stream<ordered>"},
            {"builtin.draw.procedural", "draw<procedural>"},
            {"builtin.dispatch.compute", "dispatch<compute>"},
            {"builtin.frame.data", "storage_buffer<R5FrameData>"},
            {"builtin.frame.sunShadowData", "storage_buffer<R5SunShadowData>"},
            {"builtin.frame.drawCount", "uint"},
            {"builtin.frame.viewIndex", "uint"},
            {"builtin.frame.rainViewIndex", "uint"},
            {"builtin.frame.sunCascade0ViewIndex", "uint"},
            {"builtin.frame.sunCascade1ViewIndex", "uint"},
            {"builtin.frame.sunCascade2ViewIndex", "uint"},
            {"builtin.environment.cloud0", "texture2d<environment>"},
            {"builtin.environment.cloud1", "texture2d<environment>"},
            {"builtin.environment.sky0", "texture_cube<environment>"},
            {"builtin.environment.sky1", "texture_cube<environment>"},
            {"builtin.environment.rain", "texture2d<environment>"},
            {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
            {"builtin.scene.dynamicGeometries", "storage_buffer<R5GeometryRecord>"},
            {"builtin.scene.dynamicIndexData", "byte_address_buffer"},
            {"builtin.scene.dynamicVertexData", "byte_address_buffer"},
            {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
            {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
            {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
            {"builtin.scene.materialSamplers", "sampler_array<16>"},
            {"builtin.scene.materialTextures", "sampled_image_array"},
            {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
            {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"}},
        &compiler).first->second;
    if (!runtime.active())
    {
        std::string diagnostics;
        Require(runtime.stage_reload(path, diagnostics) &&
                runtime.publish_pending_at_frame_boundary(),
            std::string(path) + " did not compile: " + diagnostics);
    }
    return *runtime.active();
}

struct Device
{
    explicit Device(const char* graph = GameplayGraph) : graph_path(graph)
    {
        if (core.initialize(Window) == Status::Fatal)
        {
            std::cerr << std::ifstream(Log.path).rdbuf() << "SKIP: no usable Vulkan device\n";
            Log.remove();
            std::exit(SkippedExitCode);
        }
        publish_graph();
    }
    ~Device()
    {
        core.shutdown();
        Require(!core.validation_failed(), "Vulkan validation reported an error");
    }

    void publish_graph()
    {
        const R5LoadedRenderGraph& graph = LoadGraph(graph_path);
        std::string diagnostics;
        Require(core.stage_render_graph_layout(*graph.layout_plan, *graph.resource_plan,
                    *graph.synchronization_plan, *graph.rendering_plan, diagnostics) &&
                core.publish_render_graph_layout_at_frame_boundary(diagnostics),
            "gameplay graph was not published: " + diagnostics);
    }

    MeshHandle create_mesh(std::size_t vertex_count = 3)
    {
        std::vector<VertexPositionTexcoord> vertices(vertex_count);
        vertices[1].position[0] = 1.f;
        vertices[2].position[1] = 1.f;
        constexpr std::array<std::uint32_t, 3> indices = {0, 1, 2};
        const MeshHandle mesh = core.create_static_mesh(make_static_mesh_data(
            vertices.data(), vertices.size(), indices.data(), indices.size()));
        Require(valid_handle_value(mesh), "static mesh was not created");
        return mesh;
    }

    TextureHandle reserve_texture()
    {
        const TextureHandle texture = core.reserve_sampled_image({
            .format = TextureFormat::Rgba8Unorm, .width = 4, .height = 4,
            .mip_levels = 1, .array_layers = 1});
        Require(valid_handle_value(texture), "texture was not reserved");
        return texture;
    }

    void enqueue_texture(TextureHandle texture)
    {
        R5PreparedSampledImage image;
        image.width = 4;
        image.height = 4;
        image.mip_levels = 1;
        image.array_layers = 1;
        image.data.resize(4 * 4 * 4, std::byte{0xff});
        image.subresources.push_back({.width = 4, .height = 4,
            .data_offset = 0, .data_size = image.data.size()});
        Require(core.enqueue_sampled_image(texture, std::move(image)),
            "texture upload was not queued");
    }

    SampledOpaqueMaterialHandle create_material(TextureHandle texture)
    {
        const SampledOpaqueMaterialHandle material =
            core.create_sampled_opaque_material(texture);
        Require(valid_handle_value(material), "material was not created");
        return material;
    }

    static R5GameplayDrawInput draw(std::uint32_t mesh, std::uint32_t material)
    {
        R5GameplayDrawInput input;
        input.geometry_index = mesh;
        input.material_index = material;
        input.world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        input.previous_world = input.world;
        input.index_count = 3;
        return input;
    }

    bool publish(std::span<const R5GameplayDrawInput> inputs)
    {
        std::string diagnostics;
        Require(rebuild_r5_gameplay_scene_snapshot(inputs, scene, diagnostics), diagnostics);
        scene.frame.view_projection = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        scene.frame.rain_simulation = {1, static_cast<std::uint32_t>(scene.draws.size()),
            R5GameplayInvalidIndex, 0};
        if (frame_setup)
            frame_setup(scene.frame);
        return core.publish_gameplay_scene(scene, {});
    }

    // Runs frames until the upload worker has seen the injected fault.
    void wait_for_upload_fault(TextureHandle texture, VkResult result)
    {
        ImageViewFault::hits = 0;
        ImageViewFault::result = result;
        enqueue_texture(texture);
        for (int wait = 0; ImageViewFault::hits == 0 && wait != 500; ++wait)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        ImageViewFault::result = VK_SUCCESS;
        Require(ImageViewFault::hits == 1, "the injected upload fault was not reached");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    void render(std::span<const R5GameplayDrawInput> inputs)
    {
        RequireStatus(core.begin_frame(window), Status::Success, "frame did not begin");
        Require(publish(inputs), "gameplay scene was rejected");
        RequireStatus(core.end_frame(), Status::Success, "frame did not end");
    }

    // Renders until the frame with these draws has been read back.
    ScreenshotImage capture(std::span<const R5GameplayDrawInput> inputs)
    {
        ScreenshotImage image;
        for (int frame = 0; frame != 8; ++frame)
        {
            RequireStatus(core.begin_frame(window), Status::Success, "frame did not begin");
            if (frame == 0)
                Require(core.request_screenshot(), "screenshot was not queued");
            Require(publish(inputs), "gameplay scene was rejected");
            RequireStatus(core.end_frame(), Status::Success, "frame did not end");
            if (core.take_screenshot_result(image) == ScreenshotReadbackResult::Captured)
                return image;
        }
        Fail("the frame was not captured");
    }

    std::function<void(R5GpuFrameData&)> frame_setup;
    const char* graph_path;
    HeadlessSurfaceProvider surface;
    EmptyLegacyPrograms legacy_programs;
    DiagnosticLog log;
    VulkanCore core{surface, DiagnosticLog::record, &log, &legacy_programs};
    R5GameplaySceneSnapshot scene;
    FrameWindowState window = Window;
};

void GraphSwitchDuringTextureUploadKeepsRendering()
{
    Device device;
    const TextureHandle texture = device.reserve_texture();
    const std::array draws = {Device::draw(
        device.create_mesh().slot, device.create_material(texture).slot)};
    // The fallback now occupies a bindless slot of the first graph generation.
    device.render(draws);
    device.publish_graph();
    device.enqueue_texture(texture);
    for (int frame = 0; frame != 25; ++frame)
    {
        RequireStatus(device.core.begin_frame(device.window), Status::Success,
            "completing an upload after a graph switch lost the frame");
        RequireStatus(device.core.end_frame(), Status::Success, "frame did not end");
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    device.render(draws);
    Require(!device.core.fatal_failed(), "graph switch during streaming was fatal");
}

void UnusableDrawsAreOmittedAndReportedOnce()
{
    Device device;
    const TextureHandle texture = device.reserve_texture();
    const std::uint32_t mesh = device.create_mesh().slot;
    const std::uint32_t material = device.create_material(texture).slot;
    std::array draws = {Device::draw(mesh, material), Device::draw(1000, material),
        Device::draw(mesh, 1000), Device::draw(mesh, material)};
    draws[3].world[0] = std::numeric_limits<float>::quiet_NaN();
    for (int frame = 0; frame != 3; ++frame)
        device.render(draws);
    Require(device.log.count("XRAY_R5_GAMEPLAY_OMISSION") == 1,
        "omitted draws must be reported exactly once");
}

void AbortedFrameIsPresentedAndRecoverable()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    for (int frame = 0; frame != 5; ++frame)
    {
        RequireStatus(device.core.begin_frame(device.window), Status::Success,
            "frame did not begin");
        if (frame == 2)
            Require(device.core.request_screenshot(), "screenshot was not queued");
        RequireStatus(device.core.abort_frame(), Status::Success, "frame did not abort");
        RequireStatus(device.core.end_frame(), Status::Success, "aborted frame did not end");
    }
    ScreenshotImage image;
    Require(device.core.take_screenshot_result(image) == ScreenshotReadbackResult::Captured,
        "aborted frame was not captured");
    for (std::size_t offset = 0; offset != image.pixels.size(); offset += 4)
        Require(image.pixels[offset] == 0 && image.pixels[offset + 1] == 0 &&
                image.pixels[offset + 2] == 0,
            "aborted frame presented undefined content");
    device.render(draws);
    Require(!device.core.fatal_failed(), "aborting a frame was fatal");
}

void ResizeStopsFramesUntilTheGraphIsRestaged()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    device.render(draws);
    device.window = ResizedWindow;
    for (int attempt = 0; attempt != 2; ++attempt)
        RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated,
            "a frame started with graph resources of the old size");
    device.publish_graph();
    const auto* graph = device.core.active_render_graph_layout();
    Require(graph && graph->extent.width == ResizedWindow.pixel_extent.width &&
            graph->extent.height == ResizedWindow.pixel_extent.height,
        "the restaged graph kept the old extent");
    device.render(draws);
}

void FailedTextureUploadKeepsTheFallback()
{
    Device device;
    const TextureHandle failed = device.reserve_texture();
    const std::array draws = {Device::draw(
        device.create_mesh().slot, device.create_material(failed).slot)};
    device.render(draws);
    // The fault also arrives while a frame is being recorded.
    RequireStatus(device.core.begin_frame(device.window), Status::Success, "frame did not begin");
    device.wait_for_upload_fault(failed, VK_ERROR_OUT_OF_DEVICE_MEMORY);
    Require(device.publish(draws), "gameplay scene was rejected");
    RequireStatus(device.core.end_frame(), Status::Success,
        "a failed texture upload lost the frame");
    device.render(draws);

    // The worker must still serve other textures.
    device.enqueue_texture(device.reserve_texture());
    for (int frame = 0; frame != 10; ++frame)
    {
        device.render(draws);
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    Require(!device.core.fatal_failed(), "a failed texture upload was fatal");
}

void DeviceLossDuringAnUploadIsFatal()
{
    Device device;
    device.wait_for_upload_fault(device.reserve_texture(), VK_ERROR_DEVICE_LOST);
    Require(device.core.begin_frame(device.window) == Status::Fatal &&
            device.core.fatal_failed(),
        "a device lost by the upload worker went unnoticed");
}

void RepeatedLevelLoadsReclaimGeometryMemory()
{
    Device device;
    const std::uint32_t material =
        device.create_material(device.reserve_texture()).slot;
    const std::uint32_t persistent = device.create_mesh().slot;
    device.render(std::array{Device::draw(persistent, material)});
    const std::uint64_t baseline =
        device.core.geometry_arena_statistics().device.allocated_bytes;
    // Two of these exceed one 64 MiB chunk.
    constexpr std::size_t LevelVertices = 800'000;
    for (int level = 0; level != 3; ++level)
    {
        const std::array meshes = {
            device.create_mesh(LevelVertices), device.create_mesh(LevelVertices)};
        const std::array draws = {Device::draw(persistent, material),
            Device::draw(meshes[0].slot, material), Device::draw(meshes[1].slot, material)};
        // Leaves frames in flight, except for a level that is never drawn.
        for (int frame = 0; frame != 3 && level != 1; ++frame)
            device.render(draws);
        Require(device.core.geometry_arena_statistics().device.allocated_bytes > baseline,
            "the level did not allocate geometry memory");
        for (const MeshHandle mesh : meshes)
            Require(device.core.destroy_mesh(mesh), "level mesh was not destroyed");
        Require(device.core.geometry_arena_statistics().device.allocated_bytes == baseline,
            "the level unload kept geometry memory");
        // A frame without a new world must not read the unloaded level.
        RequireStatus(device.core.begin_frame(device.window), Status::Success,
            "the frame after a level unload did not begin");
        RequireStatus(device.core.end_frame(), Status::Success,
            "the frame after a level unload did not end");
        device.render(draws);
    }
}

// A quad in clip space. Its color reaches the shader through the packed normal.
struct Quad
{
    Quad(std::array<float, 4> rectangle, float depth, std::uint32_t argb,
        std::uint32_t draw_flags = 0) : flags(draw_flags)
    {
        for (std::size_t corner = 0; corner != 4; ++corner)
        {
            vertices[corner].position = {rectangle[corner % 2 ? 2 : 0],
                rectangle[corner / 2 ? 3 : 1], depth};
            vertices[corner].normal_hemi = argb;
        }
    }
    R5GameplayDrawInput draw(std::uint32_t material) const
    {
        static constexpr std::array<std::uint32_t, 6> indices = {0, 1, 2, 2, 1, 3};
        R5GameplayDrawInput input = Device::draw(R5GameplayInvalidIndex, material);
        input.index_count = 6;
        input.flags = R5GameplayDrawOrdered | flags;
        input.dynamic_canonical_vertices = vertices;
        input.dynamic_indices = indices;
        return input;
    }
    std::array<R5CanonicalVertex, 4> vertices;
    std::uint32_t flags;
};

using Color = std::array<double, 3>;

Color Blend(const Color& below, const Color& above, double alpha)
{
    Color result;
    for (std::size_t channel = 0; channel != 3; ++channel)
        result[channel] = below[channel] * (1.0 - alpha) + above[channel] * alpha;
    return result;
}

void RequirePixel(const Device& device, const ScreenshotImage& image, std::uint32_t x,
    std::uint32_t y, const Color& expected, const std::string& message)
{
    const VkFormat format =
        device.core.active_render_graph_layout()->external_present_format;
    const bool srgb = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB;
    const bool bgra = image.format == ScreenshotPixelFormat::Bgra8;
    const std::uint8_t* pixel = image.pixels.data() + (y * image.extent.width + x) * 4;
    bool equal = true;
    std::string detail;
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        double value = std::clamp(expected[channel], 0.0, 1.0);
        if (srgb)
            value = value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1 / 2.4) - 0.055;
        const int actual = pixel[bgra ? 2 - channel : channel];
        equal = equal && std::abs(actual - value * 255.0) <= 2.0;
        detail += " " + std::to_string(actual) + "/" + std::to_string(value * 255.0);
    }
    Require(equal, message + " at " + std::to_string(x) + "," + std::to_string(y) +
        ", actual/expected:" + detail);
}

void OrderedDrawsBlendInPlaceInSubmissionOrder()
{
    Device device("tests/ordered.json");
    const std::uint32_t material =
        device.create_material(device.reserve_texture()).slot;
    // The unordered draw takes a slot of the scene, but not of the stream.
    const R5GameplayDrawInput world =
        Device::draw(device.create_mesh().slot, material);
    const Quad red({-1, -1, 1, 1}, 0.4f, 0x80ff0000);
    const Quad green({-1, -1, 1, 0}, 0.3f, 0x8000ff00);
    const Quad behind_wall({-1, -1, 1, 1}, 0.7f, 0xff0000ff);
    const Quad multiply({-1, 0, 1, 1}, 0.4f, 0xff4080ff, 0x100);
    constexpr Color background = {0.25, 0.25, 0.25};
    constexpr double alpha = 128.0 / 255.0;
    const auto over = [](const Color& below, const Color& above, double opacity, bool open) {
        return Blend(below, above, open ? opacity * 0.5 : opacity);
    };
    constexpr Color Red = {1, 0, 0}, Green = {0, 1, 0}, Blue = {0, 0, 1};
    for (const bool red_first : {true, false})
    {
        std::vector<R5GameplayDrawInput> draws = {world, behind_wall.draw(material)};
        draws.push_back((red_first ? red : green).draw(material));
        draws.push_back((red_first ? green : red).draw(material));
        draws.push_back(multiply.draw(material));
        const ScreenshotImage image = device.capture(draws);
        for (const bool open : {false, true})
        {
            const std::uint32_t x = open ? 240 : 80;
            // The wall hides the blue quad in the left half.
            const Color base = open ? over(background, Blue, 1.0, true) : background;
            const Color both = red_first ?
                over(over(base, Red, alpha, open), Green, alpha, open) :
                over(over(base, Green, alpha, open), Red, alpha, open);
            RequirePixel(device, image, x, 45, both, "overlapping draws lost their order");
            Color multiplied = over(base, Red, alpha, open);
            multiplied[0] *= 64.0 / 255.0;
            multiplied[1] *= 128.0 / 255.0;
            RequirePixel(device, image, x, 135, multiplied,
                "a multiplied draw did not scale the draws below it");
        }
    }

    // Many more overlapping layers than one GPU batch holds, in both orders.
    for (const bool red_last : {true, false})
    {
        std::vector<R5GameplayDrawInput> layers = {world};
        Color expected = background;
        for (int layer = 0; layer != 300; ++layer)
        {
            const bool is_red = (layer % 2 != 0) == red_last;
            layers.push_back((is_red ? red : green).draw(material));
            expected = Blend(expected, is_red ? Red : Green, alpha);
        }
        const ScreenshotImage first = device.capture(layers);
        RequirePixel(device, first, 80, 45, expected, "a deep stack lost its order");
        Require(device.capture(layers).pixels == first.pixels,
            "the same ordered draws rendered differently in a second frame");
    }
    // A frame without ordered draws keeps the target untouched.
    RequirePixel(device, device.capture(std::array{world}), 80, 45, background,
        "an empty ordered stream changed its target");
    Require(!device.core.fatal_failed(), "ordered blending was fatal");
}

// The production graph against a CPU copy of R4 particle.vs and particle.ps.
void ParticlesBlendOverTheSceneLikeR4()
{
    constexpr double Near = 0.1, Far = 100.0, DepthScale = Far / (Far - Near);
    struct
    {
        double fog_near = 1000.0, fog_far = 2000.0;
        bool soft = true;
    } settings;
    Device device;
    device.frame_setup = [&settings](R5GpuFrameData& frame) {
        // A row-vector projection with a 90 degree field of view that looks
        // along z, so x / z and y / z are the clip-space position.
        constexpr float projection[16] = {1, 0, 0, 0, 0, 1, 0, 0,
            0, 0, static_cast<float>(DepthScale), 1,
            0, 0, static_cast<float>(-DepthScale * Near), 0};
        for (auto* matrix : {&frame.view_projection, &frame.hud_view_projection})
            store_r5_gameplay_matrix(projection, *matrix);
        for (auto* matrix : {&frame.inverse_view_projection, &frame.inverse_hud_view_projection})
            store_r5_gameplay_inverse_matrix(projection, *matrix);
        frame.resolution_and_inverse = {320, 180, 1.f / 320, 1.f / 180};
        frame.fog_parameters = {static_cast<float>(settings.fog_near),
            static_cast<float>(settings.fog_far), 0, 0};
        frame.renderer_settings0[1] = settings.soft ? 1 : 0;
    };
    const TextureHandle texture = device.reserve_texture();
    const std::uint32_t material = device.create_material(texture).slot;
    device.enqueue_texture(texture);

    const auto quad = [](double left, double top, double right, double bottom, double z,
                          std::uint32_t argb, std::uint32_t flags) {
        return Quad({static_cast<float>(left * z), static_cast<float>(top * z),
            static_cast<float>(right * z), static_cast<float>(bottom * z)},
            static_cast<float>(z), argb, flags);
    };
    // The opaque wall covers the left half at 10 m; the right half is sky.
    constexpr double WallDistance = 10.0;
    const Quad wall_quad = quad(-1, -1, 0, 1, WallDistance, 0xff80ff80, 0);
    static constexpr std::array<std::uint32_t, 12> both_sides = {
        0, 1, 2, 2, 1, 3, 2, 1, 0, 3, 1, 2};
    R5GameplayDrawInput wall = wall_quad.draw(material);
    wall.flags = 0;
    wall.dynamic_indices = both_sides;
    wall.index_count = both_sides.size();
    // Nearer than the fog, so that it stays opaque. Draw order is submission order.
    const Quad base = quad(-1, -1, 1, 1, 1.5, 0xff406080, r5_ordered_draw_flags(R5DrawBlend::Alpha));
    static constexpr Color Base = {64 / 255.0, 96 / 255.0, 128 / 255.0};
    // The first frames sample the fallback until the texture has arrived.
    for (int frame = 0; frame != 25; ++frame)
    {
        device.render(std::array{wall});
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }

    struct Particle
    {
        R5DrawBlend blend;
        double distance;
        bool hud = false;
    };
    constexpr std::uint32_t Argb = 0x99cc6633;
    const auto expected = [&settings](const Particle& particle, bool over_wall) {
        std::array<double, 4> source = {204 / 255.0, 102 / 255.0, 51 / 255.0, 153 / 255.0};
        if (over_wall && !particle.hud && particle.distance > WallDistance)
            return Base;
        const double separation =
            WallDistance - DepthScale * (particle.distance - Near) - 0.1;
        if (settings.soft && over_wall && separation >= -0.2)
        {
            const double x = std::clamp(separation * 1.3, 0.0, 1.0);
            const double fade = x > 0.5 ? 1 - 2 * (1 - x) * (1 - x) : 2 * x * x;
            for (double& channel : source)
                channel *= fade;
        }
        const double plane_distance =
            particle.distance - DepthScale * Near / (DepthScale + 1);
        const double fog = std::clamp(1 - (plane_distance - settings.fog_near) /
            (settings.fog_far - settings.fog_near), 0.0, 1.0);
        source[3] *= fog * fog;
        Color result;
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const double color = source[channel];
            const double below = Base[channel];
            result[channel] =
                particle.blend == R5DrawBlend::Alpha ? color * source[3] + below * (1 - source[3]) :
                particle.blend == R5DrawBlend::Add ? color + below :
                particle.blend == R5DrawBlend::AlphaAdd ? color * source[3] + below :
                below * color;
        }
        return result;
    };
    const auto check = [&](const std::string& name, double distance, bool hud) {
        constexpr std::array blends = {R5DrawBlend::Alpha, R5DrawBlend::Add,
            R5DrawBlend::AlphaAdd, R5DrawBlend::Multiply};
        std::vector<Quad> quads;
        for (std::size_t band = 0; band != blends.size(); ++band)
        {
            const double top = -1.0 + 0.5 * static_cast<double>(band);
            quads.push_back(quad(-1, top, 1, top + 0.5, distance, Argb,
                r5_ordered_draw_flags(blends[band]) | (hud ? 1U : 0U)));
        }
        std::vector<R5GameplayDrawInput> draws = {wall, base.draw(material)};
        for (const Quad& particle : quads)
            draws.push_back(particle.draw(material));
        const ScreenshotImage image = device.capture(draws);
        for (std::size_t band = 0; band != blends.size(); ++band)
        {
            for (const bool over_wall : {true, false})
            {
                RequirePixel(device, image, over_wall ? 80 : 240,
                    static_cast<std::uint32_t>(22 + 45 * band),
                    expected({blends[band], distance, hud}, over_wall),
                    name + ", blend " + std::to_string(band));
            }
        }
    };
    check("particles in clear air", 4.0, false);
    check("soft particles at a wall", 9.5, false);
    check("particles behind a wall", 12.0, false);
    check("HUD particles beyond a wall", 12.0, true);
    settings.soft = false;
    check("hard particles at a wall", 9.5, false);
    settings.fog_near = 2.0;
    settings.fog_far = 12.0;
    check("particles in fog", 7.0, false);

    // The same smoke and fire, far to near and near to far.
    settings.fog_near = 1000.0;
    settings.fog_far = 2000.0;
    const Quad smoke = quad(-1, -1, 1, 1, 4.0, Argb, r5_ordered_draw_flags(R5DrawBlend::Alpha));
    const Quad fire = quad(-1, -1, 1, 1, 3.0, 0x40a04000, r5_ordered_draw_flags(R5DrawBlend::Add));
    constexpr Color Smoke = {204 / 255.0, 102 / 255.0, 51 / 255.0};
    constexpr Color Fire = {160 / 255.0, 64 / 255.0, 0};
    const auto add = [&](Color color) {
        for (std::size_t channel = 0; channel != 3; ++channel)
            color[channel] += Fire[channel];
        return color;
    };
    RequirePixel(device, device.capture(std::array{wall, base.draw(material),
        smoke.draw(material), fire.draw(material)}), 80, 90,
        add(Blend(Base, Smoke, 0.6)), "fire in front of smoke");
    RequirePixel(device, device.capture(std::array{wall, base.draw(material),
        fire.draw(material), smoke.draw(material)}), 80, 90,
        Blend(add(Base), Smoke, 0.6), "fire behind smoke");
    Require(!device.core.fatal_failed(), "blended particles were fatal");
}

void Run(const char* name, void (*test)())
{
    Log.write(std::string("test ") + name);
    test();
}
} // namespace

int main()
{
    Run("FailedTextureUploadKeepsTheFallback", FailedTextureUploadKeepsTheFallback);
    Run("DeviceLossDuringAnUploadIsFatal", DeviceLossDuringAnUploadIsFatal);
    Run("RepeatedLevelLoadsReclaimGeometryMemory", RepeatedLevelLoadsReclaimGeometryMemory);
    Run("GraphSwitchDuringTextureUploadKeepsRendering", GraphSwitchDuringTextureUploadKeepsRendering);
    Run("UnusableDrawsAreOmittedAndReportedOnce", UnusableDrawsAreOmittedAndReportedOnce);
    Run("AbortedFrameIsPresentedAndRecoverable", AbortedFrameIsPresentedAndRecoverable);
    Run("OrderedDrawsBlendInPlaceInSubmissionOrder", OrderedDrawsBlendInPlaceInSubmissionOrder);
    Run("ParticlesBlendOverTheSceneLikeR4", ParticlesBlendOverTheSceneLikeR4);
    Run("ResizeStopsFramesUntilTheGraphIsRestaged", ResizeStopsFramesUntilTheGraphIsRestaged);
    Log.remove();
    return EXIT_SUCCESS;
}
