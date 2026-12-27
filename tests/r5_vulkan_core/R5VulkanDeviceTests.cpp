// Runs VulkanCore on a real driver through a headless surface. A software
// driver such as lavapipe is sufficient. Exits with 77 (skipped) when the
// machine cannot provide a device that the core accepts.
//
// Every run writes its diagnostics to r5_vulkan_device_<pid>.log in the working
// directory and removes the file only on success. A failure or crash leaves it.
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
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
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

bool ReadShaderFile(void* context, std::string_view path, std::vector<std::byte>& bytes)
{
    const auto& root = *static_cast<const std::filesystem::path*>(context);
    std::ifstream input(root / std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!input)
        return false;
    bytes.resize(static_cast<std::size_t>(input.tellg()));
    input.seekg(0);
    return bytes.empty() || input.read(reinterpret_cast<char*>(bytes.data()),
        static_cast<std::streamsize>(bytes.size())).good();
}

// The production gameplay graph, compiled once and shared by every test.
const R5LoadedRenderGraph& GameplayGraph()
{
    static std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    static R5RenderGraphShaderCompiler compiler(ReadShaderFile, &root);
    static R5RenderGraphRuntime runtime(ReadShaderFile, &root,
        {{"builtin.draw_stream.ui", "draw_stream<ui>"},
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
        &compiler);
    if (!runtime.active())
    {
        std::string diagnostics;
        Require(runtime.stage_reload("r5/rendergraphs/gameplay.json", diagnostics) &&
                runtime.publish_pending_at_frame_boundary(),
            "gameplay graph did not compile: " + diagnostics);
    }
    return *runtime.active();
}

struct Device
{
    Device()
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
        const R5LoadedRenderGraph& graph = GameplayGraph();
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
    Run("ResizeStopsFramesUntilTheGraphIsRestaged", ResizeStopsFramesUntilTheGraphIsRestaged);
    Log.remove();
    return EXIT_SUCCESS;
}
