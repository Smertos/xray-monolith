// Runs VulkanCore on a real driver through a headless surface. A software
// driver such as lavapipe is sufficient. Exits with 77 (skipped) when the
// machine cannot provide a device that the core accepts.
//
// Every run writes its diagnostics to r5_vulkan_device_<pid>.log in the working
// directory and removes the file only on success. A failure or crash leaves it.
#include "R5LightWorld.h"
#include "R5OrderedDraws.h"
#include "R5RenderGraphRuntime.h"
#include "R5RenderGraphShaderCompiler.h"
#include "R5DdsImage.h"
#include "R5FrameCapture.h"
#include "R5RenderGraphVulkanLayout.h"
#include "R5SavePicture.h"
#include "R5ShaderCache.h"
#include "R5ShaderProgram.h"
#include "R5SpotShadowAtlas.h"
#include "R5SunCascades.h"
#include "R5TextureRetention.h"
#include "R5VulkanCore.h"
#include "ShaderCompiler.h"
#include "../../src/xrProfiler/FrameHistory.h"

#include <dlfcn.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <numbers>
#include <span>
#include <numeric>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace r5_vulkan_device_tests
{
using namespace xray::render::r5;

constexpr int SkippedExitCode = 77;
constexpr FrameWindowState Window = {{320, 180}, false};
constexpr FrameWindowState ResizedWindow = {{200, 120}, false};

// Shared by every test of the process; the core also reports from its worker.
struct RunLog
{
    // Not in the constructor, which also runs in the other tests of the executable.
    void open() { file.open(path); }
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
    std::ofstream file;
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

// Leaves one format in the list that the surface offers.
struct SurfaceFormatFilter
{
    static inline VkFormat only = VK_FORMAT_UNDEFINED;
    static inline bool matched = false;
    static inline PFN_vkGetPhysicalDeviceSurfaceFormatsKHR get_formats = nullptr;

    static VKAPI_ATTR VkResult VKAPI_CALL get(VkPhysicalDevice device, VkSurfaceKHR surface,
        std::uint32_t* count, VkSurfaceFormatKHR* formats)
    {
        std::uint32_t offered_count = 0;
        VkResult result = get_formats(device, surface, &offered_count, nullptr);
        std::vector<VkSurfaceFormatKHR> offered(offered_count);
        if (result == VK_SUCCESS)
            result = get_formats(device, surface, &offered_count, offered.data());
        if (result != VK_SUCCESS)
            return result;
        const auto filtered = std::ranges::find(offered, only, &VkSurfaceFormatKHR::format);
        if (filtered != offered.end())
        {
            matched = true;
            offered = {*filtered};
        }
        if (formats)
            std::copy_n(offered.begin(), std::min<std::size_t>(*count, offered.size()), formats);
        *count = static_cast<std::uint32_t>(offered.size());
        return VK_SUCCESS;
    }
};

// Makes the window system report errors for the next calls.
struct SurfaceFault
{
    static inline VkResult acquire = VK_SUCCESS;
    static inline VkResult present = VK_SUCCESS;
    static inline VkResult swapchain = VK_SUCCESS;
    // How often there is no surface to be had.
    static inline int missing_surfaces = 0;
    static inline int surfaces = 0;
    static inline PFN_vkAcquireNextImageKHR acquire_image = nullptr;
    static inline PFN_vkQueuePresentKHR queue_present = nullptr;
    static inline PFN_vkCreateSwapchainKHR create_swapchain = nullptr;

    static VKAPI_ATTR VkResult VKAPI_CALL get_image(VkDevice device, VkSwapchainKHR chain,
        std::uint64_t timeout, VkSemaphore semaphore, VkFence fence, std::uint32_t* index)
    {
        const VkResult injected = std::exchange(acquire, VK_SUCCESS);
        return injected != VK_SUCCESS ? injected :
            acquire_image(device, chain, timeout, semaphore, fence, index);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL show(VkQueue queue, const VkPresentInfoKHR* info)
    {
        const VkResult injected = std::exchange(present, VK_SUCCESS);
        return injected != VK_SUCCESS ? injected : queue_present(queue, info);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL create(VkDevice device,
        const VkSwapchainCreateInfoKHR* info, const VkAllocationCallbacks* allocator,
        VkSwapchainKHR* chain)
    {
        const VkResult injected = std::exchange(swapchain, VK_SUCCESS);
        return injected != VK_SUCCESS ? injected : create_swapchain(device, info, allocator, chain);
    }
    static PFN_vkVoidFunction replace(const char* name, PFN_vkVoidFunction function)
    {
        const std::string_view wanted = name;
        if (wanted == "vkAcquireNextImageKHR")
        {
            acquire_image = reinterpret_cast<PFN_vkAcquireNextImageKHR>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(get_image);
        }
        if (wanted == "vkQueuePresentKHR")
        {
            queue_present = reinterpret_cast<PFN_vkQueuePresentKHR>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(show);
        }
        if (wanted == "vkCreateSwapchainKHR")
        {
            create_swapchain = reinterpret_cast<PFN_vkCreateSwapchainKHR>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(create);
        }
        return function;
    }
};

struct TimestampCount
{
    static inline std::atomic<unsigned> written = 0;
    static inline PFN_vkCmdWriteTimestamp2 write_timestamp = nullptr;

    static VKAPI_ATTR void VKAPI_CALL write(VkCommandBuffer command, VkPipelineStageFlags2 stage,
        VkQueryPool pool, std::uint32_t query)
    {
        ++written;
        write_timestamp(command, stage, pool, query);
    }
    static PFN_vkVoidFunction replace(const char* name, PFN_vkVoidFunction function)
    {
        if (std::string_view(name) != "vkCmdWriteTimestamp2")
            return function;
        write_timestamp = reinterpret_cast<PFN_vkCmdWriteTimestamp2>(function);
        return reinterpret_cast<PFN_vkVoidFunction>(write);
    }
};

// Transient graph resources share memory with each other and with the previous
// frame. This fills each one with garbage where its lifetime starts, so that a
// pass that reads what nobody wrote changes the picture. This does not prove the
// wait for the previous frame: synchronization validation misses its absence.
// R5RenderGraphSynchronizationTests checks that barrier in the plan.
struct TransientGarbage
{
    static inline std::mutex mutex;
    // Only the graph creates images and buffers without transfer usage and waits
    // for all commands before it uses them.
    static inline std::unordered_map<VkImage, bool> images; // true for depth
    static inline std::unordered_set<VkBuffer> buffers;
    static inline std::atomic<unsigned> filled_images = 0;
    static inline std::atomic<unsigned> filled_buffers = 0;
    // First uses without a barrier for writes through other resources.
    static inline std::atomic<unsigned> unguarded = 0;
    static inline PFN_vkCreateImage create_image = nullptr;
    static inline PFN_vkDestroyImage destroy_image = nullptr;
    static inline PFN_vkCreateBuffer create_buffer = nullptr;
    static inline PFN_vkDestroyBuffer destroy_buffer = nullptr;
    static inline PFN_vkCmdPipelineBarrier2 pipeline_barrier = nullptr;
    static inline PFN_vkCmdClearColorImage clear_color = nullptr;
    static inline PFN_vkCmdClearDepthStencilImage clear_depth = nullptr;
    static inline PFN_vkCmdFillBuffer fill_buffer = nullptr;

    static VKAPI_ATTR VkResult VKAPI_CALL new_image(VkDevice device,
        const VkImageCreateInfo* info, const VkAllocationCallbacks* allocator, VkImage* image)
    {
        VkImageCreateInfo changed = *info;
        changed.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        const VkResult result = create_image(device, &changed, allocator, image);
        if (result == VK_SUCCESS && changed.usage != info->usage)
        {
            const std::lock_guard lock(mutex);
            images[*image] =
                (info->usage & VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
        }
        return result;
    }
    static VKAPI_ATTR void VKAPI_CALL delete_image(
        VkDevice device, VkImage image, const VkAllocationCallbacks* allocator)
    {
        {
            const std::lock_guard lock(mutex);
            images.erase(image);
        }
        destroy_image(device, image, allocator);
    }
    static VKAPI_ATTR VkResult VKAPI_CALL new_buffer(VkDevice device,
        const VkBufferCreateInfo* info, const VkAllocationCallbacks* allocator, VkBuffer* buffer)
    {
        VkBufferCreateInfo changed = *info;
        changed.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        const VkResult result = create_buffer(device, &changed, allocator, buffer);
        if (result == VK_SUCCESS && changed.usage != info->usage)
        {
            const std::lock_guard lock(mutex);
            buffers.insert(*buffer);
        }
        return result;
    }
    static VKAPI_ATTR void VKAPI_CALL delete_buffer(
        VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* allocator)
    {
        {
            const std::lock_guard lock(mutex);
            buffers.erase(buffer);
        }
        destroy_buffer(device, buffer, allocator);
    }
    static VKAPI_ATTR void VKAPI_CALL barrier(
        VkCommandBuffer command, const VkDependencyInfo* info)
    {
        std::vector<VkImageMemoryBarrier2> image_barriers(info->pImageMemoryBarriers,
            info->pImageMemoryBarriers + info->imageMemoryBarrierCount);
        std::vector<VkBufferMemoryBarrier2> buffer_barriers(info->pBufferMemoryBarriers,
            info->pBufferMemoryBarriers + info->bufferMemoryBarrierCount);
        std::vector<VkImageMemoryBarrier2> first_images;
        std::vector<VkBufferMemoryBarrier2> first_buffers;
        std::vector<bool> depth;
        {
            const std::lock_guard lock(mutex);
            for (VkImageMemoryBarrier2& use : image_barriers)
            {
                const auto image = images.find(use.image);
                if (use.oldLayout != VK_IMAGE_LAYOUT_UNDEFINED || image == images.end())
                    continue;
                first_images.push_back(use);
                depth.push_back(image->second);
                add_fill(use);
            }
            for (VkBufferMemoryBarrier2& use : buffer_barriers)
            {
                if (use.srcStageMask != VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT ||
                    !buffers.contains(use.buffer))
                    continue;
                first_buffers.push_back(use);
                add_fill(use);
            }
        }
        if (first_images.empty() && first_buffers.empty())
            return pipeline_barrier(command, info);
        std::vector<VkMemoryBarrier2> memory_barriers(
            info->pMemoryBarriers, info->pMemoryBarriers + info->memoryBarrierCount);
        std::vector<VkMemoryBarrier2> first_memory;
        for (VkMemoryBarrier2& reuse : memory_barriers)
        {
            const auto covers = [&reuse](const auto& use) {
                return (use.dstStageMask & ~reuse.dstStageMask) == 0 &&
                    (use.dstAccessMask & ~reuse.dstAccessMask) == 0;
            };
            if (reuse.srcStageMask == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT &&
                (reuse.srcAccessMask & VK_ACCESS_2_MEMORY_WRITE_BIT) != 0 &&
                std::ranges::all_of(first_images, covers) &&
                std::ranges::all_of(first_buffers, covers))
            {
                first_memory.push_back(reuse);
                first_memory.back().dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
                first_memory.back().dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                add_fill(reuse);
            }
        }
        unguarded += first_memory.empty();
        for (VkImageMemoryBarrier2& use : first_images)
        {
            use.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
            use.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            use.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        }
        for (VkBufferMemoryBarrier2& use : first_buffers)
        {
            use.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
            use.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        }
        const VkDependencyInfo before = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .memoryBarrierCount = static_cast<std::uint32_t>(first_memory.size()),
            .pMemoryBarriers = first_memory.data(),
            .bufferMemoryBarrierCount = static_cast<std::uint32_t>(first_buffers.size()),
            .pBufferMemoryBarriers = first_buffers.data(),
            .imageMemoryBarrierCount = static_cast<std::uint32_t>(first_images.size()),
            .pImageMemoryBarriers = first_images.data()};
        pipeline_barrier(command, &before);
        for (std::size_t index = 0; index != first_images.size(); ++index)
        {
            const VkImageMemoryBarrier2& use = first_images[index];
            constexpr VkClearColorValue color = {{1000.f, -1000.f, 1000.f, .7f}};
            constexpr VkClearDepthStencilValue distance = {.37f, 0};
            if (depth[index])
                clear_depth(command, use.image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &distance, 1, &use.subresourceRange);
            else
                clear_color(command, use.image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &color, 1, &use.subresourceRange);
            ++filled_images;
        }
        for (const VkBufferMemoryBarrier2& use : first_buffers)
        {
            fill_buffer(command, use.buffer, use.offset, use.size, 0xdeadbeefU);
            ++filled_buffers;
        }
        VkDependencyInfo after = *info;
        after.pMemoryBarriers = memory_barriers.data();
        after.pImageMemoryBarriers = image_barriers.data();
        after.pBufferMemoryBarriers = buffer_barriers.data();
        pipeline_barrier(command, &after);
    }
    static void add_fill(auto& use)
    {
        use.srcStageMask |= VK_PIPELINE_STAGE_2_CLEAR_BIT;
        use.srcAccessMask |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
    }
    static PFN_vkVoidFunction replace(const char* name, PFN_vkVoidFunction function)
    {
        const auto swap = [function]<typename Function>(Function& original, Function hook) {
            original = reinterpret_cast<Function>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(hook);
        };
        const std::string_view wanted = name;
        if (wanted == "vkCreateImage")
            return swap(create_image, new_image);
        if (wanted == "vkDestroyImage")
            return swap(destroy_image, delete_image);
        if (wanted == "vkCreateBuffer")
            return swap(create_buffer, new_buffer);
        if (wanted == "vkDestroyBuffer")
            return swap(destroy_buffer, delete_buffer);
        if (wanted == "vkCmdPipelineBarrier2")
            return swap(pipeline_barrier, barrier);
        if (wanted == "vkCmdClearColorImage")
            clear_color = reinterpret_cast<PFN_vkCmdClearColorImage>(function);
        if (wanted == "vkCmdClearDepthStencilImage")
            clear_depth = reinterpret_cast<PFN_vkCmdClearDepthStencilImage>(function);
        if (wanted == "vkCmdFillBuffer")
            fill_buffer = reinterpret_cast<PFN_vkCmdFillBuffer>(function);
        return function;
    }
};

// Makes the driver report an error for image views while an upload runs, or the
// loader report that no validation layer is installed.
struct ImageViewFault
{
    static inline bool hide_layers = false;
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
    static VKAPI_ATTR VkResult VKAPI_CALL no_layers(
        std::uint32_t* count, VkLayerProperties*)
    {
        *count = 0;
        return VK_SUCCESS;
    }
    static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL device_proc(
        VkDevice device, const char* name)
    {
        const PFN_vkVoidFunction function = get_device_proc_addr(device, name);
        if (std::strcmp(name, "vkCreateImageView") != 0)
            return function ? SurfaceFault::replace(
                name, TimestampCount::replace(name, TransientGarbage::replace(name, function))) : nullptr;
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
        if (std::strcmp(name, "vkGetPhysicalDeviceSurfaceFormatsKHR") == 0 && function)
        {
            SurfaceFormatFilter::get_formats =
                reinterpret_cast<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(SurfaceFormatFilter::get);
        }
        if (std::strcmp(name, "vkGetDeviceProcAddr") == 0 && function)
        {
            get_device_proc_addr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(function);
            return reinterpret_cast<PFN_vkVoidFunction>(device_proc);
        }
        if (hide_layers && std::strcmp(name, "vkEnumerateInstanceLayerProperties") == 0)
            return reinterpret_cast<PFN_vkVoidFunction>(no_layers);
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
        ++SurfaceFault::surfaces;
        if (SurfaceFault::missing_surfaces > 0)
        {
            --SurfaceFault::missing_surfaces;
            return false;
        }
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

// The UI draws with R4's stub_notransform_t.vs and stub_default.ps. These say
// the same, with the bindings that the R4 corpus reflects to. The renderer
// compiles the first one with -fvk-invert-y, so y grows to the bottom here.
constexpr std::string_view UiVertexSource = R"hlsl(
struct Output { float4 position : SV_Position; float2 uv : TEXCOORD0; float4 color : COLOR0; };
Output main([[vk::location(0)]] float4 position : POSITIONT,
    [[vk::location(1)]] float2 uv : TEXCOORD0, [[vk::location(2)]] float4 color : COLOR0)
{
    Output output;
    output.position = float4(position.x * 2.0 / 320.0 - 1.0,
        position.y * 2.0 / 180.0 - 1.0, position.zw);
    output.uv = uv;
    output.color = color.bgra;
    return output;
}
)hlsl";
constexpr std::string_view UiFragmentSource = R"hlsl(
[[vk::binding(6)]] SamplerState smp_base;
[[vk::binding(7)]] Texture2D s_base;
struct Input { float4 position : SV_Position; float2 uv : TEXCOORD0; float4 color : COLOR0; };
float4 main(Input input) : SV_Target
{
    return s_base.Sample(smp_base, input.uv) * input.color;
}
)hlsl";

struct NoIncludes final : xray::shader::IncludeResolver
{
    bool load(std::string_view, std::vector<std::byte>&) override { return false; }
};

// Graph-only frames never bind the other legacy R4 pipelines, but
// initialization still creates them from shader sources that ship only with the
// game. An empty entry point satisfies pipeline creation.
class EmptyLegacyPrograms final : public R5ShaderProgramProvider
{
public:
    bool load_spirv(const R5ShaderProgramKey& program,
        std::vector<std::byte>& spirv, std::string&) override
    {
        const bool fragment = program.stage == R5ShaderStage::Fragment;
        if (program.source_identity == "stub_notransform_t" ||
            program.source_identity == "stub_default")
        {
            static const xray::shader::DxcCompiler compiler;
            const std::string_view source = fragment ? UiFragmentSource : UiVertexSource;
            const auto source_bytes = std::as_bytes(std::span(source));
            NoIncludes includes;
            auto result = compiler.compile(make_r5_shader_compile_request(program,
                {source_bytes.begin(), source_bytes.end()}), includes);
            Require(result.succeeded(), "UI program did not compile: " + result.diagnostics);
            spirv = std::move(result.object);
            return true;
        }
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
        "work": {"source": "builtin.draw_stream.transparent", "type": "draw_stream<ordered>", "operation": "draw_ordered"},
        "inputs": {
            "color": {"source": "fill.color", "type": "image2d<scene_color>", "access": "read_write", "binding": {"class": "color_attachment", "location": 0, "load": "load", "store": "store"}},
            "depth": {"source": "fill.depth", "type": "image2d<depth>", "binding": {"class": "depth_attachment", "load": "load", "store": "store"}},
            "depthTexture": {"source": "fill.depth", "type": "image2d<depth>", "binding": {"class": "sampled_image", "visibility": ["fragment"]}},
            "draws": {"source": "builtin.scene.draws", "type": "storage_buffer<R5DrawRecord>", "binding": {"class": "storage_buffer", "visibility": ["vertex"]}}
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

struct Draw
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    nointerpolation uint multiply : TEXCOORD0;
};

Draw vs_draw(uint index : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    R5DrawRecord draw = draws[drawIndex];
    uint64_t vertex = r5_vertex_address(draw.vertexAddress, index);
    uint color = r5_vertex_surface(vertex).normal;
    Draw output;
    output.position = float4(r5_vertex_place(vertex).position, 1.0);
    output.color = float4((color >> 16u) & 255u, (color >> 8u) & 255u, color & 255u, color >> 24u) / 255.0;
    output.multiply = draw.flags & 0x1000u;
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

// The shaders of the game, or a copy that takes the long way to the same image.
enum class Shaders
{
    Shipped,
    // Every pixel visits every light.
    WithoutLightTiles,
    // All leaves are far ones, which one pass draws.
    WithoutNearLeaves,
    // No solid surface has its depth before the pass that draws them all.
    WithoutNearSolids,
    // Every surface may see the sun, so all shadow maps of the sun are drawn.
    WithoutClosedRooms,
    // The whole maps of the sun are drawn, with all casters.
    WithoutSunBounds,
    // The leaves in the maps of the sun and the far ones keep the order of the culling.
    WithoutLeafOrder,
    // Every surface takes all samples of the soft sun shadows.
    WithoutBlockerSearch,
    // Solid things and leaves that others hide are drawn, too.
    WithoutHiddenTest,
    // The terrain reads all four layers everywhere.
    WithAllLayers,
    // What lies beside a view is drawn, too.
    WithoutSphereTest,
    // Grass that nobody can see is drawn, too.
    WithoutGrassTest,
    // Only the grass that is left out, and before everything else.
    UnseenGrass,
    // The same files, with 32 bits for each value.
    WithoutHalfFloats,
};

template <Shaders Variant>
bool ReadChangedShaderFile(void* context, std::string_view path, std::vector<std::byte>& bytes)
{
    if (!ReadShaderFile(context, path, bytes))
        return false;
    constexpr std::array<std::string_view, 3> Change =
        Variant == Shaders::WithoutLightTiles ? std::array<std::string_view, 3>{
            "lighting/light_tiles.hlsl", "lightCount > 2u;", "lightCount >999;"} :
        Variant == Shaders::WithoutNearLeaves ? std::array<std::string_view, 3>{
            "compute/cull_classify.hlsl", "NearLeafDistance = 40.0", "NearLeafDistance = -9e9"} :
        Variant == Shaders::WithoutNearSolids ? std::array<std::string_view, 3>{
            "compute/cull_classify.hlsl", "NearSolidDistance = 40.0", "NearSolidDistance = -9e9"} :
        Variant == Shaders::WithoutSphereTest ? std::array<std::string_view, 3>{
            "compute/cull_classify.hlsl", "sphere.xyz, 1.0)) < -reach", "sphere.xyz, 1.0)) < -9e9  "} :
        Variant == Shaders::WithoutGrassTest || Variant == Shaders::UnseenGrass ? std::array<std::string_view, 3>{
            "compute/cull_grass.hlsl",
            "{\n        blade = sourceBlades[run.firstBlade + member];\n        visible = !r5_box_unseen(r5_blade_box(run, blade));",
            Variant == Shaders::UnseenGrass ?
            "{blade=sourceBlades[run.firstBlade+member];visible=r5_box_unseen(r5_blade_box(run,blade));                          " :
            "{blade=sourceBlades[run.firstBlade+member];visible=run.bladeCount<999u||!r5_box_unseen(r5_blade_box(run,blade));    "} :
        Variant == Shaders::WithoutHiddenTest ? std::array<std::string_view, 3>{
            "compute/cull_classify.hlsl",
            // No frame has so many draws. The test must still read the depths.
            "testable && r5_box_unseen(box);\n    uint streamIndex;",
            "drawIndex>1e5&&r5_box_unseen(box);uint streamIndex;  "} :
        Variant == Shaders::WithoutBlockerSearch ? std::array<std::string_view, 3>{
            "lighting/deferred_light.hlsl", "R5_SUN_NOTHING = 0.001", "R5_SUN_NOTHING = -99.0"} :
        Variant == Shaders::WithAllLayers ? std::array<std::string_view, 3>{
            "geometry/rigid_surface.hlsl", "weights[layer] != 0.0", "weights[layer] > -9.0"} :
        Variant == Shaders::WithoutLeafOrder ? std::array<std::string_view, 3>{
            // The shader must still read the depths.
            "compute/order_leaves.hlsl", "count > R5_ORDERED_LEAVES", "count>alphaDepths[0]*0e0 "} :
        Variant == Shaders::WithoutSunBounds ? std::array<std::string_view, 3>{
            // Twice the edge of a map, of which cs_sun_views_begin takes the half.
            "compute/sun_views.hlsl", "R5_NO_EDGE = 0x7fffffff", "R5_NO_EDGE = -0x2000000"} :
        std::array<std::string_view, 3>{
            "compute/sun_views.hlsl", "R5_SEES_SKY = 2.5", "R5_SEES_SKY = -99"};
    if (path.ends_with(Change[0]))
    {
        constexpr std::string_view Old = Change[1], New = Change[2];
        static_assert(Old.size() == New.size());
        const auto found = std::ranges::search(bytes, std::as_bytes(std::span(Old)));
        Require(!found.empty(), std::string(path) + " has changed");
        std::ranges::copy(std::as_bytes(std::span(New)), found.begin());
    }
    if (Variant == Shaders::UnseenGrass && path.ends_with("geometry/rigid_surface.hlsl"))
    {
        constexpr std::string_view Old = "output.position = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));\n        output.normalAndHemi = float4(r5_grass_normal";
        constexpr std::string_view New = "output.position=mul(frameData[0].viewProjection,float4(worldPosition,1))*float4(1,1,0,1); output.normalAndHemi=float4(r5_grass_normal";
        static_assert(Old.size() == New.size());
        const auto found = std::ranges::search(bytes, std::as_bytes(std::span(Old)));
        Require(!found.empty(), "vs_grass has changed");
        std::ranges::copy(std::as_bytes(std::span(New)), found.begin());
    }
    return true;
}

constexpr const char* GameplayGraph = "r5/rendergraphs/gameplay.json";

// Compiles each graph once and shares it between the tests.
const R5LoadedRenderGraph& LoadGraph(
    const char* path, Shaders shaders = Shaders::Shipped, bool half_floats = true)
{
    static std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
    static R5RenderGraphShaderCompiler shipped(ReadShaderFile, &root);
    static R5RenderGraphShaderCompiler without_tiles(
        ReadChangedShaderFile<Shaders::WithoutLightTiles>, &root);
    static R5RenderGraphShaderCompiler without_near_leaves(
        ReadChangedShaderFile<Shaders::WithoutNearLeaves>, &root);
    static R5RenderGraphShaderCompiler without_near_solids(
        ReadChangedShaderFile<Shaders::WithoutNearSolids>, &root);
    static R5RenderGraphShaderCompiler without_closed_rooms(
        ReadChangedShaderFile<Shaders::WithoutClosedRooms>, &root);
    static R5RenderGraphShaderCompiler without_sun_bounds(
        ReadChangedShaderFile<Shaders::WithoutSunBounds>, &root);
    static R5RenderGraphShaderCompiler without_leaf_order(
        ReadChangedShaderFile<Shaders::WithoutLeafOrder>, &root);
    static R5RenderGraphShaderCompiler without_blocker_search(
        ReadChangedShaderFile<Shaders::WithoutBlockerSearch>, &root);
    static R5RenderGraphShaderCompiler without_hidden_test(
        ReadChangedShaderFile<Shaders::WithoutHiddenTest>, &root);
    static R5RenderGraphShaderCompiler with_all_layers(
        ReadChangedShaderFile<Shaders::WithAllLayers>, &root);
    static R5RenderGraphShaderCompiler without_sphere_test(
        ReadChangedShaderFile<Shaders::WithoutSphereTest>, &root);
    static R5RenderGraphShaderCompiler without_grass_test(
        ReadChangedShaderFile<Shaders::WithoutGrassTest>, &root);
    static R5RenderGraphShaderCompiler unseen_grass(
        ReadChangedShaderFile<Shaders::UnseenGrass>, &root);
    static std::map<std::tuple<std::string, Shaders, bool>, R5RenderGraphRuntime> runtimes;
    R5RenderGraphShaderCompiler& compiler = shaders == Shaders::WithoutLightTiles ? without_tiles :
        shaders == Shaders::WithoutNearLeaves ? without_near_leaves :
        shaders == Shaders::WithoutNearSolids ? without_near_solids :
        shaders == Shaders::WithoutClosedRooms ? without_closed_rooms :
        shaders == Shaders::WithoutSunBounds ? without_sun_bounds :
        shaders == Shaders::WithoutLeafOrder ? without_leaf_order :
        shaders == Shaders::WithoutBlockerSearch ? without_blocker_search :
        shaders == Shaders::WithoutHiddenTest ? without_hidden_test :
        shaders == Shaders::WithAllLayers ? with_all_layers :
        shaders == Shaders::WithoutSphereTest ? without_sphere_test :
        shaders == Shaders::WithoutGrassTest ? without_grass_test :
        shaders == Shaders::UnseenGrass ? unseen_grass : shipped;
    compiler.use_half_floats(half_floats);
    R5RenderGraphRuntime& runtime = runtimes.try_emplace(
        {path, shaders, half_floats}, ReadShaderFile, &root,
        std::vector<R5RenderGraphBuiltin>{{"builtin.draw_stream.ui", "draw_stream<ui>"},
            {"builtin.draw_stream.captured_ui", "draw_stream<ui>"},
            {"builtin.draw_stream.wallmarks", "draw_stream<ordered>"},
            {"builtin.draw_stream.water", "draw_stream<ordered>"},
            {"builtin.draw_stream.transparent", "draw_stream<ordered>"},
            {"builtin.draw_stream.distortion", "draw_stream<ordered>"},
            {"builtin.draw_stream.flares", "draw_stream<ordered>"},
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
            {"builtin.frame.gamma", "float"},
            {"builtin.frame.brightness", "float"},
            {"builtin.frame.contrast", "float"},
            {"builtin.frame.wetViewIndex", "uint"},
            {"builtin.environment.cloud0", "texture2d<environment>"},
            {"builtin.environment.cloud1", "texture2d<environment>"},
            {"builtin.environment.sky0", "texture_cube<environment>"},
            {"builtin.environment.sky1", "texture_cube<environment>"},
            {"builtin.environment.environment0", "texture_cube<environment>"},
            {"builtin.environment.environment1", "texture_cube<environment>"},
            {"builtin.environment.materialCurves", "texture3d<environment>"},
            {"builtin.environment.rain", "texture2d<environment>"},
            {"builtin.environment.rainSplash", "texture2d<environment>"},
            {"builtin.environment.waterNormal", "texture2d<environment>"},
            {"builtin.environment.waterDistortion", "texture2d<environment>"},
            {"builtin.environment.waterFoam", "texture2d<environment>"},
            {"builtin.environment.sunDisc", "texture2d<environment>"},
            {"builtin.environment.reflectionWeapon", "texture_cube<environment>"},
            {"builtin.environment.reflectionWindow", "texture_cube<environment>"},
            {"builtin.environment.reflectionCone", "texture_cube<environment>"},
            {"builtin.environment.smaaArea", "texture2d<environment>"},
            {"builtin.environment.smaaSearch", "texture2d<environment>"},
            {"builtin.environment.noise", "texture2d<environment>"},
            {"builtin.environment.waterFlow", "texture2d<environment>"},
            {"builtin.environment.waterSplashes", "texture2d_array<environment>"},
            {"builtin.environment.colorMap0", "texture2d<environment>"},
            {"builtin.environment.colorMap1", "texture2d<environment>"},
            {"builtin.environment.visorCracks", "texture2d<environment>"},
            {"builtin.scene.draws", "storage_buffer<R5DrawRecord>"},
            {"builtin.scene.geometries", "storage_buffer<R5GeometryRecord>"},
            {"builtin.scene.boxes", "storage_buffer<R5DrawBox>"},
            {"builtin.scene.instances", "storage_buffer<R5InstanceRecord>"},
            {"builtin.scene.grassBlades", "storage_buffer<R5GrassBlade>"},
            {"builtin.scene.grassBatches", "storage_buffer<R5GrassBatch>"},
            {"builtin.scene.grassRuns", "storage_buffer<R5GrassRun>"},
            {"builtin.scene.lights", "storage_buffer<R5LightRecord>"},
            {"builtin.scene.localShadows", "storage_buffer<R5LocalShadowRecord>"},
            {"builtin.scene.materialSamplers", "sampler_array<16>"},
            {"builtin.scene.materialTextures", "sampled_image_array"},
            {"builtin.scene.materials", "storage_buffer<R5MaterialRecord>"},
            {"builtin.scene.skinBatches", "storage_buffer<R5SkinBatch>"},
            {"builtin.scene.skinnedVertices", "storage_buffer<R5CanonicalVertex>"},
            {"builtin.scene.skins", "storage_buffer<R5SkinMatrix>"}},
        &compiler).first->second;
    if (!runtime.active())
    {
        std::string diagnostics;
        const bool compiled = runtime.stage_reload(path, diagnostics) &&
            runtime.publish_pending_at_frame_boundary();
        Require(compiled, std::string(path) + " did not compile: " + diagnostics);
    }
    return *runtime.active();
}

struct DeviceOptions
{
    const char* graph = GameplayGraph;
    bool request_validation = true;
    bool require_validation = true;
    R5ShaderCacheStorage* pipeline_cache = nullptr;
    // Without them, the UI uses bootstrap_ui.vert and bootstrap_ui.frag.
    bool game_shaders = true;
};

struct Device
{
    explicit Device(const char* graph) : Device(DeviceOptions{.graph = graph}) {}
    explicit Device(const DeviceOptions& options = {})
        : graph_path(options.graph),
          core(surface, DiagnosticLog::record, &log,
              options.game_shaders ? &legacy_programs : nullptr, options.request_validation,
              options.pipeline_cache)
    {
        // Without the layer the tests would pass without checking Vulkan usage.
        const bool initialized = core.initialize(Window) != Status::Fatal;
        if (!initialized || (options.require_validation && !core.validation_enabled()))
        {
            std::cerr << std::ifstream(Log.path).rdbuf() << (initialized ?
                "SKIP: the Vulkan validation layer is not installed\n" :
                "SKIP: no usable Vulkan device\n");
            core.shutdown();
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

    // The shaders use 16-bit floats like the game, if the device has them.
    void publish_graph(Shaders shaders = Shaders::Shipped)
    {
        const R5LoadedRenderGraph& graph = LoadGraph(graph_path, shaders,
            shaders != Shaders::WithoutHalfFloats && core.shader_float16());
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

    void enqueue_texture(TextureHandle texture, std::array<std::uint8_t, 4> color = {
        0xff, 0xff, 0xff, 0xff})
    {
        R5PreparedSampledImage image;
        image.width = 4;
        image.height = 4;
        image.mip_levels = 1;
        image.array_layers = 1;
        for (int pixel = 0; pixel != 16; ++pixel)
        {
            for (const std::uint8_t channel : color)
                image.data.push_back(std::byte{channel});
        }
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
        return core.publish_gameplay_scene(scene, images);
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
    // Uniform textures, ready for use. The exposure has settled as well: as in R4
    // it starts near one half, and a new value takes two frames to arrive.
    std::vector<TextureHandle> create_color_textures(
        std::span<const std::array<std::uint8_t, 4>> colors)
    {
        std::vector<TextureHandle> textures;
        std::vector<R5GameplayDrawInput> draws;
        const std::uint32_t mesh = create_mesh().slot;
        for (const auto& color : colors)
        {
            textures.push_back(reserve_texture());
            draws.push_back(draw(mesh, create_material(textures.back()).slot));
            enqueue_texture(textures.back(), color);
        }
        const auto ready = [&] {
            return std::ranges::all_of(textures, [this](TextureHandle texture) {
                return core.sampled_image_ready(texture);
            });
        };
        Require(!ready(), "a texture was ready before its upload");
        for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
            render(draws);
        Require(ready(), "the textures did not arrive");
        return textures;
    }

    std::vector<std::uint32_t> create_color_materials(
        std::initializer_list<std::array<std::uint8_t, 4>> colors)
    {
        std::vector<std::uint32_t> materials;
        for (const TextureHandle texture : create_color_textures(colors))
            materials.push_back(create_material(texture).slot);
        return materials;
    }

    R5GameplayEnvironmentImages images;
    const char* graph_path;
    HeadlessSurfaceProvider surface;
    EmptyLegacyPrograms legacy_programs;
    DiagnosticLog log;
    VulkanCore core;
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

void EachFrameTellsTheAgeOfItsInput()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    xray::profiler::FrameHistory& history = xray::profiler::frame_history();
    constexpr std::size_t count = 60;
    for (std::size_t frame = 0; frame != count; ++frame)
    {
        // Also without the waits, as with r5_late_input 0.
        device.core.wait_before_input(frame % 20 != 0);
        history.begin_frame();
        device.render(draws);
    }
    const std::vector<xray::profiler::FrameTimes> frames = history.frames();
    // The last two frames are not finished yet.
    for (const auto& frame : std::span(frames).last(count - 1).first(count - 3))
    {
        Require(frame.input_delay_ms >= frame.gpu_ms && frame.gpu_ms > 0.f,
            "a frame has no input, or was finished before it began");
        Require(frame.input_delay_ms < 10000.f, "the clocks of the GPU and of the processor differ");
    }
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

void EveryFrameStartsItsTransientsWithGarbage()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    device.render(draws);
    const unsigned images = TransientGarbage::filled_images;
    const unsigned buffers = TransientGarbage::filled_buffers;
    device.render(draws);
    device.render(draws);
    // The counts of the gameplay graph: all its transient images, and all its
    // transient buffers without the counters.
    const auto& plan = device.core.active_render_graph_layout()->resource_plan;
    const auto expected_images = std::ranges::count(plan.images,
        R5RenderGraphImageLifetime::Transient, &R5RenderGraphImageResourcePlan::lifetime);
    const auto expected_buffers = std::ranges::count_if(plan.buffers, [](const auto& buffer) {
        return buffer.lifetime == R5RenderGraphBufferLifetime::Transient &&
            (buffer.usage & R5RenderGraphBufferTransferDestination) == 0; });
    Require(TransientGarbage::filled_images - images == 2 * expected_images &&
            TransientGarbage::filled_buffers - buffers == 2 * expected_buffers,
        "a transient resource did not start each frame with garbage: " +
            std::to_string(TransientGarbage::filled_images - images) + " of " +
            std::to_string(2 * expected_images) + " images and " +
            std::to_string(TransientGarbage::filled_buffers - buffers) + " of " +
            std::to_string(2 * expected_buffers) + " buffers");
    Require(TransientGarbage::unguarded == 0,
        "a transient did not wait for writes through other resources in its memory");
}

void CaptureHasTheImagesOfTheFrame()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_color_materials({{200, 40, 40, 255}}).front())};
    const auto check = [&](const std::string& name) {
        const std::uint32_t allocations = device.core.video_memory().allocation_count;
        const ScreenshotImage expected = device.capture(draws);
        device.core.request_capture();
        device.render(draws);
        std::vector<CapturedImage> images;
        Require(device.core.take_capture(images), name + ": no capture");
        const VkExtent2D frame = {expected.extent.width, expected.extent.height};
        for (const char* source : {"gameplay_rigid.albedo", "gameplay_rigid.normal",
                 "gameplay_rigid.material", "gameplay_near_solid_depth.depth", "gameplay_sun_shadow_opaque0.depth",
                 "gameplay_sun_shadow_opaque1.depth", "gameplay_sun_shadow_opaque2.depth",
                 "gameplay_local_shadow_clear.depth", "gameplay_lighting.sceneColor", "final"})
        {
            const auto image = std::ranges::find(images, source, &CapturedImage::source);
            Require(image != images.end(), name + ": the capture has no " + source);
            Require(!convert_capture_image(*image, {}).pixels.empty(), name + ": damaged " + source);
            const bool map = std::string_view(source).contains("shadow");
            Require(map || (image->extent.width == frame.width && image->extent.height == frame.height),
                name + ": wrong size of " + source);
        }
        const auto find = [&](const char* source) {
            return *std::ranges::find(images, source, &CapturedImage::source);
        };
        // The mesh covers a part of the frame.
        const CapturedImage depth = find("gameplay_near_solid_depth.depth");
        std::vector<float> depths(depth.bytes.size() / sizeof(float));
        std::memcpy(depths.data(), depth.bytes.data(), depth.bytes.size());
        const auto covered = std::ranges::count_if(depths, [](float value) { return value < 1.f; });
        Require(covered != 0 && covered != std::ssize(depths), name + ": the depth is not that of the scene");
        const CapturedImage final = find("final");
        Require(std::memcmp(final.bytes.data(), expected.pixels.data(), expected.pixels.size()) == 0,
            name + ": the final picture differs from a screenshot");
        // The copies must change neither the next frames nor the memory.
        Require(device.capture(draws).pixels == expected.pixels, name + ": the capture changed the picture");
        Require(!device.core.take_capture(images), name + ": the capture came twice");
        Require(device.core.video_memory().allocation_count <= allocations, name + ": the capture keeps memory");
    };
    check("first size");
    // The capture lists these times.
    const auto& nodes = device.core.frame_statistics().nodes;
    const auto skinning = std::ranges::find(nodes, std::string_view("gameplay_skinning"), &FrameStatisticsNode::name);
    Require(skinning != nodes.end() && skinning->active && skinning->gpu.available,
        "the node that moves animated vertices has no GPU time");
    const auto stamps_of_a_frame = [&] {
        const unsigned before = TimestampCount::written;
        device.render(draws);
        return TimestampCount::written - before;
    };
    const unsigned with_passes = stamps_of_a_frame();
    device.core.measure_passes(false);
    const unsigned without_passes = stamps_of_a_frame();
    Require(with_passes == 2 * std::ranges::count(nodes, true, &FrameStatisticsNode::active) &&
            without_passes == 2,
        "wrong time stamps: " + std::to_string(with_passes) + " with and " +
            std::to_string(without_passes) + " without r5_pass_times");
    for (int frame = 0; frame != 3; ++frame)
        device.render(draws);
    Require(device.core.frame_statistics().gpu.available,
        "the frame has no GPU time without r5_pass_times");
    Require(std::ranges::none_of(nodes, [](const FrameStatisticsNode& node) { return node.active; }),
        "a pass is measured without r5_pass_times");
    device.window = ResizedWindow;
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.render(draws);
    check("second size");

    // A frame without content cannot be captured, so the next one is.
    device.core.request_capture();
    RequireStatus(device.core.begin_frame(device.window), Status::Success, "frame did not begin");
    RequireStatus(device.core.abort_frame(), Status::Success, "frame was not aborted");
    RequireStatus(device.core.end_frame(), Status::Success, "aborted frame did not end");
    std::vector<CapturedImage> images;
    Require(!device.core.take_capture(images), "an aborted frame was captured");
    device.render(draws);
    Require(device.core.take_capture(images) && images.size() > 1, "the request was lost");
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

void LostSurfaceIsMadeAgain()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    // As the device adapter: a new swapchain may need new graph resources.
    const auto render_again = [&] {
        for (int attempt = 0; attempt != 100; ++attempt)
        {
            const Status status = device.core.begin_frame(device.window);
            Require(status != Status::Fatal, "a lost surface was fatal");
            if (status == Status::Success)
            {
                Require(device.publish(draws), "gameplay scene was rejected");
                return device.core.end_frame();
            }
            if (status == Status::SwapchainRecreated)
                device.publish_graph();
            else
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        Fail("the surface did not come back");
    };
    const auto expect_new_surface = [&](const std::string& name, int surfaces) {
        const int before = SurfaceFault::surfaces;
        const Status status = render_again();
        Require(status == Status::Success || status == Status::SwapchainRecreated,
            name + " lost the frame loop");
        for (int frame = 0; frame != 3; ++frame)
            RequireStatus(render_again(), Status::Success, name + ": a later frame failed");
        Require(SurfaceFault::surfaces - before == surfaces, name + ": wrong number of new surfaces");
        Require(!device.core.recovering_surface() && !device.core.fatal_failed(),
            name + " was not recovered");
        Log.write(name + ": recovered");
    };
    device.render(draws);

    SurfaceFault::acquire = VK_ERROR_SURFACE_LOST_KHR;
    expect_new_surface("a surface lost before a frame", 1);
    SurfaceFault::present = VK_ERROR_SURFACE_LOST_KHR;
    expect_new_surface("a surface lost after a frame", 1);
    device.window = ResizedWindow;
    SurfaceFault::swapchain = VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
    expect_new_surface("a failed resize", 1);
    // The compositor needs a moment.
    SurfaceFault::acquire = VK_ERROR_SURFACE_LOST_KHR;
    SurfaceFault::missing_surfaces = 2;
    expect_new_surface("a surface that comes back later", 3);
}

void SurfaceThatStaysLostIsFatal()
{
    Device device;
    SurfaceFault::acquire = VK_ERROR_SURFACE_LOST_KHR;
    SurfaceFault::missing_surfaces = std::numeric_limits<int>::max();
    const auto start = std::chrono::steady_clock::now();
    while (device.core.begin_frame(device.window) == Status::Skipped)
    {
        Require(std::chrono::steady_clock::now() - start < std::chrono::seconds(10),
            "the renderer never gave up on a lost surface");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    SurfaceFault::missing_surfaces = 0;
    Require(device.core.fatal_failed() && device.core.failure() == VK_ERROR_SURFACE_LOST_KHR,
        "a surface that stays lost must name the reason");
    Require(std::chrono::steady_clock::now() - start > std::chrono::seconds(4),
        "the renderer gave up too early");
}

void LostDeviceIsFatalAtOnce()
{
    Device device;
    SurfaceFault::acquire = VK_ERROR_DEVICE_LOST;
    RequireStatus(device.core.begin_frame(device.window), Status::Fatal, "a lost device went unnoticed");
    // What the game does next must not hide the reason.
    device.core.recreate_swapchain(device.window);
    Require(device.core.failure() == VK_ERROR_DEVICE_LOST, "the reason of the failure was lost");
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

void TextureStagingIsReleasedWhenIdle()
{
    Device device;
    const TextureHandle first = device.reserve_texture();
    const std::array draws = {Device::draw(
        device.create_mesh().slot, device.create_material(first).slot)};
    const auto upload = [&](TextureHandle texture) {
        device.enqueue_texture(texture);
        for (int frame = 0; frame != 500 && !device.core.sampled_image_ready(texture); ++frame)
            device.render(draws);
        Require(device.core.sampled_image_ready(texture), "the texture did not arrive");
    };
    upload(first);
    const auto released = [&] { return device.log.count("XRAY_R5_TEXTURE_STAGING"); };
    Require(released() == 0, "staging memory was released right after an upload");
    for (int frame = 0; frame != 125; ++frame)
        device.render(draws);
    Require(released() == 1, "idle staging memory was not released once");
    upload(device.reserve_texture());
}

R5PreparedSampledImage MippedImage(std::uint32_t extent, bool cutout = false)
{
    R5PreparedSampledImage image;
    image.width = image.height = extent;
    image.array_layers = 1;
    image.cutout = cutout;
    for (std::uint32_t size = extent; size != 0; size /= 2)
    {
        const std::size_t bytes = std::size_t{size} * size * 4;
        image.subresources.push_back({.mip_level = image.mip_levels++, .width = size,
            .height = size, .data_offset = image.data.size(), .data_size = bytes});
        image.data.resize(image.data.size() + bytes, std::byte{0xff});
    }
    return image;
}

// What R5RenderInterface does with the textures of a level, without the game.
struct FakeLevels
{
    struct Entry
    {
        std::string name;
        TextureHandle texture;
        SampledOpaqueMaterialHandle material;
        std::uint64_t used_in_level = 0;
    };
    Device device;
    std::uint32_t mesh = device.create_mesh().slot;
    std::vector<Entry> textures;
    std::vector<std::size_t> new_index;
    R5TextureRetention retention;
    R5TextureRetention::Clock::time_point now{std::chrono::hours(1)};
    int uploads = 0;

    void draw(int frames)
    {
        std::vector<R5GameplayDrawInput> draws;
        for (const Entry& entry : textures)
        {
            if (valid_handle_value(entry.material))
                draws.push_back(Device::draw(mesh, entry.material.slot));
        }
        for (int frame = 0; frame != frames; ++frame)
            device.render(draws);
    }
    void unload()
    {
        for (Entry& entry : textures)
        {
            if (valid_handle_value(entry.material))
                Require(device.core.destroy_sampled_opaque_material(entry.material),
                    "a material was not destroyed");
            entry.material = {};
        }
        retention.level_unloaded();
    }
    void load(const std::vector<std::string>& names)
    {
        for (const std::string& name : names)
        {
            auto entry = std::ranges::find(textures, name, &Entry::name);
            if (entry == textures.end())
            {
                const TextureHandle texture = device.reserve_texture();
                Require(device.core.enqueue_sampled_image(texture, MippedImage(512)),
                    "a level texture was not queued");
                ++uploads;
                entry = textures.insert(textures.end(), Entry{.name = name, .texture = texture});
            }
            entry->material = device.create_material(entry->texture);
            entry->used_in_level = retention.level();
        }
        for (int frame = 0; frame != 500 && !std::ranges::all_of(textures, [&](const Entry& entry) {
                 return device.core.sampled_image_ready(entry.texture); }); ++frame)
            draw(1);
        retention.level_loaded(now);
    }
    void scan(bool memory_short = false)
    {
        if (!memory_short && !retention.scan_due(now))
            return;
        r5_remove_entries(textures, new_index, [&](Entry& entry) {
            if (!retention.expired(
                    valid_handle_value(entry.material), entry.used_in_level, memory_short))
                return false;
            Require(device.core.destroy_sampled_image(entry.texture), "a texture was not destroyed");
            return true;
        });
    }
};

// The upload thread fills the images without the lock, so the game can destroy a
// texture at any moment in between.
void TexturesCanGoDuringTheirUpload()
{
    Device device;
    const std::uint32_t mesh = device.create_mesh().slot;
    std::vector<TextureHandle> kept;
    std::vector<TextureHandle> gone;
    for (int index = 0; index != 24; ++index)
    {
        const TextureHandle texture = device.reserve_texture();
        Require(device.core.enqueue_sampled_image(texture, MippedImage(1024)), "a texture was not queued");
        (index % 2 == 0 ? kept : gone).push_back(texture);
        if (index % 6 == 5)
        {
            for (const TextureHandle doomed : gone)
                Require(device.core.destroy_sampled_image(doomed), "a texture was not destroyed");
            gone.clear();
        }
    }
    const SampledOpaqueMaterialHandle material = device.create_material(kept[0]);
    const std::vector<R5GameplayDrawInput> draws = {Device::draw(mesh, material.slot)};
    for (int frame = 0; frame != 500 && !std::ranges::all_of(kept, [&](TextureHandle texture) {
             return device.core.sampled_image_ready(texture); }); ++frame)
        device.render(draws);
    for (int frame = 0; frame != 4; ++frame)
        device.render(draws);
    const std::uint64_t image = device.core.texture_bytes() / kept.size();
    Require(image >= 1024 * 1024 * 4 && image < 2 * 1024 * 1024 * 4,
        "the textures that stayed have " + std::to_string(device.core.texture_bytes()) + " bytes");
    Require(device.core.destroy_sampled_opaque_material(material), "the material was not destroyed");
    for (const TextureHandle texture : kept)
        Require(device.core.destroy_sampled_image(texture), "a texture was not destroyed");
    for (int frame = 0; frame != 4; ++frame)
        device.render({});
    Require(device.core.texture_bytes() == 0, "a texture that went during its upload kept its memory");
}

void TextureMemoryStaysFlatOverManyLevels()
{
    FakeLevels levels;
    std::uint64_t first_level = 0;
    std::vector<TextureHandle> shared;
    for (int level = 0; level != 6; ++level)
    {
        levels.unload();
        std::vector<std::string> names = {"shared a", "shared b", "shared c"};
        for (int own = 0; own != 5; ++own)
            names.push_back("level " + std::to_string(level) + " " + std::to_string(own));
        levels.load(names);
        levels.scan();
        levels.draw(2);
        levels.now += R5TextureRetention::Delay;
        levels.scan();
        // The last frame that could read a texture has to finish.
        levels.draw(4);
        const std::uint64_t bytes = levels.device.core.texture_bytes();
        if (level == 0)
        {
            first_level = bytes;
            for (int index = 0; index != 3; ++index)
                shared.push_back(levels.textures[index].texture);
        }
        Require(first_level > 8 * 512 * 512 * 4 && bytes == first_level,
            "the texture memory of level " + std::to_string(level) + " is " +
                std::to_string(bytes) + ", of the first one " + std::to_string(first_level));
        Require(levels.textures.size() == names.size() &&
                levels.uploads == 8 + 5 * level,
            "a level loaded a shared texture again or kept a foreign one");
        for (int index = 0; index != 3; ++index)
            Require(levels.textures[index].texture == shared[index],
                "a shared texture did not survive the level change");
    }
    // Short memory does not wait for the next level.
    levels.unload();
    levels.scan(true);
    levels.draw(4);
    Require(levels.textures.empty() && levels.device.core.texture_bytes() == 0,
        "short memory kept unused textures");
}

std::uint64_t SystemMemoryLeft = 0;

void TextureResolutionRecoversWithTheMemory()
{
    Device device;
    device.core.set_system_memory_probe([]() noexcept { return SystemMemoryLeft; });
    SystemMemoryLeft = R5SystemMemoryReserve;
    Require(device.core.texture_memory_short(1), "the system lost its reserve");
    SystemMemoryLeft += R5TextureShrinkRoom / 2;
    Require(device.core.texture_memory_short(1),
        "unused textures did not go before others shrink");
    SystemMemoryLeft = R5SystemMemoryReserve;
    const TextureHandle wall = device.reserve_texture();
    const TextureHandle grass = device.reserve_texture();
    const std::uint32_t mesh = device.create_mesh().slot;
    const std::array draws = {Device::draw(mesh, device.create_material(wall).slot),
        Device::draw(mesh, device.create_material(grass).slot)};
    const auto width = [&](TextureHandle texture) {
        SampledImageInfo info;
        Require(device.core.sampled_image_info(texture, info), "a texture is gone");
        return info.width;
    };
    const auto wait = [&] {
        for (int frame = 0; frame != 60; ++frame)
        {
            device.render(draws);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Require(device.core.sampled_image_ready(wall) && device.core.sampled_image_ready(grass),
            "a texture is not ready");
    };
    Require(device.core.enqueue_sampled_image(wall, MippedImage(1024)) &&
            device.core.enqueue_sampled_image(grass, MippedImage(1024, true)),
        "a texture was not queued");
    wait();
    Require(width(wall) == 256 && width(grass) == 512, "short memory did not shrink the textures");
    Require(device.log.count("texture memory: Textures now load at a lower resolution") == 1,
        "the lower resolution was not reported once");
    const std::uint64_t reduced = device.core.texture_bytes();
    Require(device.core.reload_reduced_textures().empty(), "short memory loaded textures again");

    SystemMemoryLeft = 4 * R5SystemMemoryReserve;
    std::vector<TextureHandle> again = device.core.reload_reduced_textures();
    Require(again.size() == 2 && device.core.reload_reduced_textures().empty(),
        "free memory did not load each texture again once");
    // The small versions stay in use until the full ones arrive.
    wait();
    Require(device.core.texture_bytes() == reduced, "a texture vanished before its reload");
    for (const TextureHandle texture : again)
        Require(device.core.enqueue_sampled_image(texture, MippedImage(1024, texture == grass)),
            "a reload was not queued");
    wait();
    Require(width(wall) == 1024 && width(grass) == 1024, "the resolution did not recover");
    const std::uint64_t full = device.core.texture_bytes();
    Require(full >= 2 * 1024 * 1024 * 4 && full < 3 * 1024 * 1024 * 4,
        "the small versions were not released: " + std::to_string(full));
    Require(device.core.reload_reduced_textures().empty(), "a full texture was loaded again");

    // A failed reload keeps what is there.
    SystemMemoryLeft = R5SystemMemoryReserve;
    const TextureHandle late = device.reserve_texture();
    Require(device.core.enqueue_sampled_image(late, MippedImage(1024)), "a texture was not queued");
    wait();
    SystemMemoryLeft = 4 * R5SystemMemoryReserve;
    again = device.core.reload_reduced_textures();
    Require(again == std::vector{late} && device.core.fail_sampled_image(late) &&
            device.core.sampled_image_ready(late) && width(late) == 256,
        "a failed reload lost the texture");
    wait();
}

void DeviceLossDuringAnUploadIsFatal()
{
    Device device;
    device.wait_for_upload_fault(device.reserve_texture(), VK_ERROR_DEVICE_LOST);
    Require(device.core.begin_frame(device.window) == Status::Fatal &&
            device.core.fatal_failed(),
        "a device lost by the upload worker went unnoticed");
}

void MeshesShareTheIndicesOfAnother()
{
    Device device;
    const std::uint32_t material = device.create_material(device.reserve_texture()).slot;
    std::array<VertexPositionTexcoord, 3> vertices = {};
    vertices[1].position[0] = 1.f;
    vertices[2].position[1] = 1.f;
    // Only the second triangle can be seen.
    constexpr std::array<std::uint16_t, 6> indices = {0, 0, 0, 0, 1, 2};
    const auto create = [&](std::size_t first, MeshHandle owner) {
        StaticMeshData data = make_static_mesh_data(vertices.data(), vertices.size(),
            indices.data() + first, indices.size() - first);
        data.index_owner = owner;
        data.index_owner_first = static_cast<std::uint32_t>(first);
        return device.core.create_static_mesh(data);
    };
    const auto used = [&] { return device.core.geometry_arena_statistics().device.used_bytes; };

    const MeshHandle plain = create(3, {});
    const ScreenshotImage expected =
        device.capture(std::array{Device::draw(plain.slot, material)});
    const std::uint64_t allocated =
        device.core.geometry_arena_statistics().device.allocated_bytes;
    for (const bool owner_first : {true, false})
    {
        for (const bool drawn : {true, false})
        {
            const MeshHandle owner = create(0, {});
            const std::uint64_t before = used();
            const MeshHandle sharer = create(3, owner);
            Require(valid_handle_value(sharer) &&
                    used() - before < sizeof(R5CanonicalVertex) * 3 + 16,
                "a mesh with shared indices uploaded its own");
            if (drawn)
                Require(device.capture(std::array{Device::draw(sharer.slot, material)}).pixels ==
                        expected.pixels, "shared indices drew something else");
            // The remaining mesh still needs the indices, uploaded or not.
            Require(device.core.destroy_mesh(owner_first ? owner : sharer),
                "a mesh with shared indices was not destroyed");
            const MeshHandle last = owner_first ? sharer : owner;
            auto draw = Device::draw(last.slot, material);
            draw.first_index = owner_first ? 0 : 3;
            for (int frame = 0; frame != 4; ++frame)
                device.render(std::array{draw});
            Require(device.capture(std::array{draw}).pixels == expected.pixels,
                "a destroyed mesh took the indices of another one along");
            Require(device.core.destroy_mesh(last), "the last user was not destroyed");
        }
    }
    // Nothing of it was uploaded when both go.
    const MeshHandle owner = create(0, {});
    const MeshHandle sharer = create(3, owner);
    Require(device.core.destroy_mesh(owner) && device.core.destroy_mesh(sharer) &&
            device.core.geometry_arena_statistics().pending_bytes == 0,
        "an upload survived all its users");
    for (int frame = 0; frame != 4; ++frame)
        device.render(std::array{Device::draw(plain.slot, material)});
    Require(device.core.geometry_arena_statistics().device.allocated_bytes == allocated,
        "shared indices kept geometry memory");

    const auto rejected = [&](MeshHandle candidate) { return !valid_handle_value(candidate); };
    Require(rejected(create(0, plain)) && rejected(create(3, sharer)),
        "a mesh accepted an owner without its indices");

    // The index buffers of a level also serve meshes with more vertices.
    constexpr std::array<std::uint16_t, 6> foreign = {7, 8, 9, 0, 1, 2};
    StaticMeshData data = make_static_mesh_data(
        vertices.data(), vertices.size(), foreign.data(), foreign.size());
    Require(rejected(device.core.create_static_mesh(data)), "a mesh accepted unknown vertices");
    data.has_foreign_indices = true;
    const MeshHandle partly = device.core.create_static_mesh(data);
    Require(device.core.validate_geometry_slice(partly, {0, 3, 3, 3}) &&
            !device.core.validate_geometry_slice(partly, {0, 3, 0, 3}),
        "the own indices were not told from the foreign ones");
    auto draw = Device::draw(partly.slot, material);
    draw.first_index = 3;
    Require(device.capture(std::array{draw}).pixels == expected.pixels,
        "foreign indices changed the picture");
}

void ValidationOnlyMeshesUploadNothing()
{
    Device device;
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    device.render(draws);
    const auto before = device.core.geometry_arena_statistics();
    const std::array<VertexPositionTexcoord, 3> vertices = {};
    constexpr std::array<std::uint16_t, 3> indices = {0, 1, 2};
    StaticMeshData data = make_static_mesh_data(
        vertices.data(), vertices.size(), indices.data(), indices.size());
    data.validation_only = true;
    const MeshHandle mesh = device.core.create_static_mesh(data);
    const auto after = device.core.geometry_arena_statistics();
    Require(valid_handle_value(mesh) && after.pending_bytes == 0 &&
            after.device.used_bytes == before.device.used_bytes,
        "a validation-only mesh used geometry memory");
    Require(device.core.validate_geometry_slice(mesh, {0, 3, 0, 3}) &&
            !device.core.validate_geometry_slice(mesh, {0, 2, 0, 3}),
        "a validation-only mesh did not check its slices");
    device.render(std::array{draws[0], Device::draw(mesh.slot, draws[0].material_index)});
    Require(device.log.count("XRAY_R5_GAMEPLAY_OMISSION") == 1,
        "a draw of a validation-only mesh was not omitted");
    Require(device.core.destroy_mesh(mesh), "a validation-only mesh was not destroyed");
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
        Require(device.core.geometry_arena_statistics().pending_bytes == 0,
            "an upload of the unloaded level is still pending");
        // A frame without a new world must not read the unloaded level.
        RequireStatus(device.core.begin_frame(device.window), Status::Success,
            "the frame after a level unload did not begin");
        RequireStatus(device.core.end_frame(), Status::Success,
            "the frame after a level unload did not end");
        device.render(draws);
        // The memory goes back when the frames that could read it have finished.
        for (int frame = 0; frame != 3; ++frame)
            device.render(draws);
        Require(device.core.geometry_arena_statistics().device.allocated_bytes == baseline,
            "the level unload kept geometry memory");
    }
}

// A quad in clip space. Its color reaches the shader through the packed normal.
struct Quad
{
    Quad(std::array<float, 4> rectangle, float depth, std::uint32_t argb,
        std::uint32_t draw_flags = r5_ordered_draw_flags(R5OrderedStream::Transparent, {})) :
        flags(draw_flags)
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
        input.flags = flags;
        input.dynamic_canonical_vertices = vertices;
        input.dynamic_indices = indices;
        return input;
    }
    std::array<R5CanonicalVertex, 4> vertices;
    std::uint32_t flags;
};

// All meshes, and the geometry that a frame brings, have their indices in one buffer.
void IndexBufferGrowsWithItsMeshes()
{
    Device device;
    const std::uint32_t material = device.create_material(device.reserve_texture()).slot;
    const MeshHandle small = device.create_mesh();
    const Quad quad({-.9f, -.9f, -.4f, -.2f}, .25f, 0xff4080c0U);
    const std::array scene = {Device::draw(small.slot, material), quad.draw(material)};
    const ScreenshotImage alone = device.capture(std::span(scene).first(1));
    const ScreenshotImage expected = device.capture(scene);
    Require(alone.pixels != expected.pixels, "the geometry of the frame was not drawn");

    // Each is larger than the buffer before it. No frame comes between the first two.
    const auto create = [&](std::size_t triangles) {
        // The triangle of create_mesh() behind a vertex that no draw may use.
        std::array<VertexPositionTexcoord, 4> vertices = {};
        vertices[0].position[0] = -7.f;
        vertices[2].position[0] = 1.f;
        vertices[3].position[1] = 1.f;
        std::vector<std::uint16_t> indices(triangles * 3);
        std::iota(indices.end() - 3, indices.end(), std::uint16_t{0});
        const MeshHandle mesh = device.core.create_static_mesh(make_static_mesh_data(
            vertices.data(), vertices.size(), indices.data(), indices.size()));
        Require(valid_handle_value(mesh), "a mesh with many indices was not created");
        auto draw = Device::draw(mesh.slot, material);
        draw.first_index = static_cast<std::uint32_t>(indices.size() - 3);
        draw.vertex_offset = 1;
        return std::pair(mesh, draw);
    };
    const auto allocated = [&] {
        return device.core.geometry_arena_statistics().device.allocated_bytes; };
    std::vector<std::pair<MeshHandle, R5GameplayDrawInput>> meshes;
    for (const std::size_t triangles : {300'000, 600'000, 1'200'000})
    {
        meshes.push_back(create(triangles));
        if (meshes.size() == 1)
            continue;
        Require(device.capture(scene).pixels == expected.pixels,
            "the buffer lost indices when it grew");
        for (const auto& [mesh, draw] : meshes)
            Require(device.capture(std::span(&draw, 1)).pixels == alone.pixels,
                "a mesh did not find its indices in the larger buffer");
    }

    // The place of a mesh serves the next one.
    const std::uint64_t before = allocated();
    for (int round = 0; round != 3; ++round)
    {
        Require(device.core.destroy_mesh(meshes[1].first), "the mesh was not destroyed");
        for (int frame = 0; frame != 4; ++frame)
            device.render(scene);
        meshes[1] = create(600'000);
        Require(device.capture(std::span(&meshes[1].second, 1)).pixels == alone.pixels &&
                device.capture(scene).pixels == expected.pixels,
            "a mesh in the place of another one drew something else");
    }
    Require(allocated() == before, "the buffer grew although a place was free");

    // Without meshes the memory goes back, also while frames bring their own geometry.
    for (const auto& [mesh, draw] : meshes)
        device.core.destroy_mesh(mesh);
    device.core.destroy_mesh(small);
    for (int frame = 0; frame != 4; ++frame)
        device.render({});
    Require(allocated() == 0, "the last mesh left geometry memory behind");
    device.capture(std::span(scene).last(1));
}

using Color = std::array<double, 3>;

Color Blend(const Color& below, const Color& above, double alpha)
{
    Color result;
    for (std::size_t channel = 0; channel != 3; ++channel)
        result[channel] = below[channel] * (1.0 - alpha) + above[channel] * alpha;
    return result;
}

void RequirePixel(const ScreenshotImage& image, std::uint32_t x,
    std::uint32_t y, const Color& expected, const std::string& message)
{
    const bool bgra = image.format == ScreenshotPixelFormat::Bgra8;
    const std::uint8_t* pixel = image.pixels.data() + (y * image.extent.width + x) * 4;
    bool equal = true;
    std::string detail;
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        const double value = std::clamp(expected[channel], 0.0, 1.0);
        const int actual = pixel[bgra ? 2 - channel : channel];
        equal = equal && std::abs(actual - value * 255.0) <= 2.0;
        detail += " " + std::to_string(actual) + "/" + std::to_string(value * 255.0);
    }
    Require(equal, message + " at " + std::to_string(x) + "," + std::to_string(y) +
        ", actual/expected:" + detail);
}

Color PixelColor(const ScreenshotImage& image, std::uint32_t x, std::uint32_t y)
{
    const bool bgra = image.format == ScreenshotPixelFormat::Bgra8;
    Color color;
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        const std::uint8_t byte = image.pixels[
            (y * image.extent.width + x) * 4 + (bgra ? 2 - channel : channel)];
        color[channel] = byte / 255.0;
    }
    return color;
}

// The upload buffer starts at 4 MiB and is replaced while a frame is recorded.
void SceneUploadGrowsWithItsContents()
{
    Device device("tests/ordered.json");
    const std::uint32_t material =
        device.create_material(device.reserve_texture()).slot;
    const R5GameplayDrawInput world =
        Device::draw(device.create_mesh().slot, material);
    const Quad red({-1, -1, 1, 1}, 0.4f, 0x80ff0000);
    std::vector<R5CanonicalVertex> padded(red.vertices.begin(), red.vertices.end());
    padded.resize(R5GameplayMaxDynamicVertices);
    // Two draws without an area. Together they need a larger buffer.
    const std::vector<R5CanonicalVertex> flat(padded.size());
    R5GameplayDrawInput nothing = red.draw(material);
    nothing.dynamic_canonical_vertices = flat;
    std::vector<R5GameplayDrawInput> draws = {world, red.draw(material), nothing, nothing};
    draws[2].dynamic_canonical_vertices = draws[3].dynamic_canonical_vertices =
        std::span(flat).first(4);
    const ScreenshotImage small = device.capture(draws);
    draws[1].dynamic_canonical_vertices = padded;
    draws[2] = draws[3] = nothing;
    for (int step = 0; step != 2; ++step)
    {
        Require(device.capture(draws).pixels == small.pixels,
            "the size of the scene upload changed the picture");
        draws[1] = red.draw(material);
    }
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
    const Quad multiply({-1, 0, 1, 1}, 0.4f, 0xff4080ff,
        r5_ordered_draw_flags(R5OrderedStream::Transparent, {}) | 0x1000);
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
            RequirePixel(image, x, 45, both, "overlapping draws lost their order");
            Color multiplied = over(base, Red, alpha, open);
            multiplied[0] *= 64.0 / 255.0;
            multiplied[1] *= 128.0 / 255.0;
            RequirePixel(image, x, 135, multiplied,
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
        RequirePixel(first, 80, 45, expected, "a deep stack lost its order");
        Require(device.capture(layers).pixels == first.pixels,
            "the same ordered draws rendered differently in a second frame");
    }
    // A frame without ordered draws keeps the target untouched.
    RequirePixel(device.capture(std::array{world}), 80, 45, background,
        "an empty ordered stream changed its target");
    Require(!device.core.fatal_failed(), "ordered blending was fatal");
}

constexpr double Near = 0.1, Far = 100.0, DepthScale = Far / (Far - Near);

// A camera at the origin that looks along z with a 90 degree field of view, so
// x / z and y / z are the clip-space position. In the game, the near plane of the hands is
// at 5 mm.
void look_along_z(R5GpuFrameData& frame, float tangent_x = 1, float tangent_y = 1,
    double hand_near = Near)
{
    const auto look = [&](double near_plane, auto& matrix, auto& inverse) {
        const double scale = Far / (Far - near_plane);
        const float projection[16] = {1 / tangent_x, 0, 0, 0, 0, 1 / tangent_y, 0, 0,
            0, 0, static_cast<float>(scale), 1,
            0, 0, static_cast<float>(-scale * near_plane), 0};
        store_r5_gameplay_matrix(projection, matrix);
        store_r5_gameplay_inverse_matrix(projection, inverse);
    };
    look(Near, frame.view_projection, frame.inverse_view_projection);
    look(hand_near, frame.hud_view_projection, frame.inverse_hud_view_projection);
    frame.resolution_and_inverse = {320, 180, 1.f / 320, 1.f / 180};
    frame.fog_parameters = {1000, 2000, 0, 0};
}

// The rectangle is in clip space, at a distance along z.
Quad quad(double left, double top, double right, double bottom, double z,
    std::uint32_t argb, std::uint32_t flags)
{
    return Quad({static_cast<float>(left * z), static_cast<float>(top * z),
        static_cast<float>(right * z), static_cast<float>(bottom * z)},
        static_cast<float>(z), argb, flags);
}

// The packed normal of a surface that faces the camera.
constexpr std::uint32_t PackedTowardCamera = 0xff008080u;

R5GameplayDrawInput opaque(const Quad& surface, std::uint32_t material)
{
    static constexpr std::array<std::uint32_t, 12> both_sides = {
        0, 1, 2, 2, 1, 3, 2, 1, 0, 3, 1, 2};
    R5GameplayDrawInput input = surface.draw(material);
    input.flags = 0;
    input.dynamic_indices = both_sides;
    input.index_count = both_sides.size();
    return input;
}

// Wallmarks change the albedo before lighting. Each marked patch of a white
// wall must look like an unmarked patch whose texture has the expected albedo.
void WallmarksMultiplyTheAlbedoLikeR4()
{
    Device device;
    device.frame_setup = [](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.environment_ambient = {1, 1, 1, 1};
    };
    constexpr std::array<std::uint8_t, 4> Blood = {90, 20, 10, 255}, Neutral = {128, 128, 128, 255};
    const std::vector<std::uint32_t> materials = device.create_color_materials(
        {{255, 255, 255, 255}, Blood, Neutral,
            {Blood[0] * 2, Blood[1] * 2, Blood[2] * 2, 255}});
    constexpr std::uint32_t Mark =
        r5_ordered_draw_flags(R5OrderedStream::Wallmarks, R5DrawBlend::Multiply2x);
    // Columns: a new mark, the reference, and marks that must not be visible.
    const Quad wall = quad(-1, -1, 1, 1, 10.0, 0xff80ff80, 0);
    const Quad reference = quad(-0.8, -1, -0.6, 1, 9.0, 0xff80ff80, 0);
    // Clipping leaves a mark slightly behind its wall; the depth bias covers it.
    const Quad fresh = quad(-1, -1, -0.8, 1, 10.005, 0, Mark);
    const Quad neutral = quad(-0.6, -1, -0.4, 1, 10.0, 0, Mark);
    const Quad expired = quad(-0.4, -1, -0.2, 1, 10.0, 0xff000000, Mark);
    const Quad behind_wall = quad(-0.2, -1, 0, 1, 10.5, 0, Mark);
    R5GameplayDrawInput decal = Device::draw(device.create_mesh().slot, materials[1]);
    decal.world = {8, 0, 0, 0, 0, 40, 0, 0, 0, 0, 1, 0, 2, -20, 10, 1};
    decal.flags = r5_ordered_draw_flags(R5OrderedStream::Wallmarks, R5DrawBlend::Replace);
    const ScreenshotImage image = device.capture(std::array{opaque(wall, materials[0]),
        opaque(reference, materials[3]), fresh.draw(materials[1]), neutral.draw(materials[2]),
        expired.draw(materials[1]), behind_wall.draw(materials[1]), decal});
    const auto pixel = [&image](double x) {
        const std::size_t column = static_cast<std::size_t>((x + 1) * 160);
        const std::uint8_t* bytes = image.pixels.data() + (90 * 320 + column) * 4;
        return std::array<int, 3>{bytes[0], bytes[1], bytes[2]};
    };
    const auto same = [](const std::array<int, 3>& left, const std::array<int, 3>& right) {
        return std::ranges::equal(left, right,
            [](int a, int b) { return std::abs(a - b) <= 2; });
    };
    const auto clean = pixel(0.1);
    std::string values;
    for (const double x : {-0.9, -0.7, -0.5, -0.3, -0.1, 0.1, 0.25})
        values += " " + std::to_string(pixel(x)[0]) + "/" + std::to_string(pixel(x)[1]);
    Require(clean[0] > 100 && !same(clean, pixel(-0.9)),
        "the wall or its mark is not visible:" + values);
    Require(same(pixel(-0.9), pixel(-0.7)), "a new mark did not multiply the albedo by two");
    Require(same(pixel(-0.5), clean), "a neutral texture changed the wall");
    Require(same(pixel(-0.3), clean), "a mark at the end of its life is visible");
    Require(same(pixel(-0.1), clean), "a mark behind the wall is visible");
    Require(!same(pixel(0.25), clean), "a level decal is missing");
    Require(!device.core.fatal_failed(), "wallmarks were fatal");
}

// The production graph against a CPU copy of R4 water.vs and water.ps. The
// water stands upright in front of the camera, so that waves do not change its
// depth.
void WaterShadesAndRefractsLikeR4()
{
    Device device;
    constexpr std::array<double, 3> Hemi = {0.3, 0.35, 0.4}, Sun = {0.5, 0.45, 0.3},
        Ambient = {0.05, 0.06, 0.07}, Light = {40 / 255.0, 50 / 255.0, 60 / 255.0};
    constexpr double SunOcclusion = 128 / 255.0, Intensity = 0.8;
    bool soft = true;
    float sun_color = 0.f, shafts = 0.f;
    // The sun shines along z, against the normal of the water.
    device.frame_setup = [&](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.environment_ambient = {0.4f, 0.4f, 0.4f, 1};
        frame.sun_direction = {0, 0, 1, 0};
        frame.renderer_settings0[2] = soft ? 1 : 0;
        frame.sun_color = {sun_color, sun_color, sun_color, 0};
        frame.sun_shafts = {shafts, 15, 0, 0};
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            frame.forward_ambient_and_water[channel] = static_cast<float>(Ambient[channel]);
            frame.forward_hemi[channel] = static_cast<float>(Hemi[channel]);
            frame.forward_sun[channel] = static_cast<float>(Sun[channel]);
        }
        frame.forward_ambient_and_water[3] = static_cast<float>(Intensity);
    };
    constexpr std::array<std::uint8_t, 4> Base = {30, 60, 20, 128};
    constexpr std::array<std::array<std::uint8_t, 4>, 7> colors = {{Base, {200, 40, 40, 255},
        {40, 40, 200, 255}, {128, 128, 255, 255}, {128, 128, 0, 255}, {255, 128, 0, 255},
        {250, 250, 250, 0}}};
    const std::vector<TextureHandle> textures = device.create_color_textures(colors);
    const auto material = [&](std::size_t index) {
        return device.create_material(textures[index]).slot;
    };
    device.images.water_normal = textures[3];
    device.images.water_distortion = textures[4];
    device.images.water_foam = textures[6];

    // The bottom lies 0.3 m below the water, and 5 m below it further up.
    constexpr double WaterDistance = 9.7;
    const Quad red = quad(-1, 0, 0, 1, WaterDistance + 0.3, 0xff80ff80, 0);
    const Quad blue = quad(0, 0, 1, 1, WaterDistance + 0.3, 0xff80ff80, 0);
    const Quad deep = quad(-1, -1, 1, 0, WaterDistance + 5, 0xff80ff80, 0);
    const std::array bottom = {opaque(red, material(1)), opaque(blue, material(2)),
        opaque(deep, material(1))};

    std::array<VertexDeferredStaticLmh, 4> vertices;
    for (std::size_t corner = 0; corner != 4; ++corner)
    {
        VertexDeferredStaticLmh& vertex = vertices[corner];
        const float x = corner % 2 ? 1.f : -1.f, y = corner / 2 ? 1.f : -1.f;
        const float distance = static_cast<float>(WaterDistance);
        std::ranges::copy(std::array{x * distance, y * distance, distance}, vertex.position);
        vertex.normal = 0xff808000; // Open sky, facing the camera.
        vertex.texcoord[0] = static_cast<std::int16_t>(x * 1024);
        vertex.texcoord[1] = static_cast<std::int16_t>(y * 1024);
        // The baked light as D3DCOLOR, where the level loader puts it.
        constexpr std::uint32_t color = 0x8028323c;
        std::memcpy(vertex.lightmap_hemi, &color, sizeof(color));
    }
    constexpr std::array<std::uint32_t, 6> indices = {0, 1, 2, 2, 1, 3};
    const MeshHandle mesh = device.core.create_static_mesh(make_static_mesh_data(
        vertices.data(), vertices.size(), indices.data(), indices.size()));
    Require(valid_handle_value(mesh), "the water mesh was not created");
    const auto draws_with_water = [&](std::string_view shader) {
        std::vector<R5GameplayDrawInput> draws(bottom.begin(), bottom.end());
        R5GameplayDrawInput& water = draws.emplace_back(Device::draw(mesh.slot, material(0)));
        water.index_count = 6;
        water.flags = r5_ordered_shader_flags(shader);
        return draws;
    };

    const ScreenshotImage dry = device.capture(bottom);
    const auto expected = [&](std::string_view shader, std::uint32_t x, std::uint32_t y,
                              double depth) {
        const Color background = PixelColor(dry, x, y);
        const double alpha = 0.55, base_alpha = Base[3] / 255.0;
        const double visible = soft ?
            std::max(1 - std::exp(-4 * depth), std::min(alpha, depth)) : alpha;
        // The normal is -z, and the sun shines along z.
        const double right = (x + 0.5) / 160 - 1, down = (y + 0.5) / 90 - 1;
        const double view_z = 1 / std::sqrt(right * right + down * down + 1);
        const double specular = 4 * std::pow(std::sqrt((1 + view_z) / 2), 256);
        Color result;
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const double light = Light[channel] + Hemi[channel] * 0.5 +
                Sun[channel] * SunOcclusion + Ambient[channel];
            double color = Base[channel] / 255.0;
            if (shader == "effects\\waterryaska")
                color *= light;
            // The neutral sky is white.
            if (shader != "effects\\waterunderground")
                color = 1 - base_alpha + color * base_alpha + Sun[channel] * specular;
            color *= light * 2;
            if (soft)
                color = 0.1 * Intensity * (1 - alpha) + color * alpha;
            result[channel] = background[channel] * (1 - visible) +
                std::min(color, 1.0) * visible;
        }
        return result;
    };
    for (const char* shader : {"effects\\waterunderground", "effects\\water",
             "effects\\waterryaska", "effects\\waterstuden"})
    {
        const ScreenshotImage image = device.capture(draws_with_water(shader));
        for (const std::uint32_t x : {100U, 220U})
        {
            RequirePixel(image, x, 120, expected(shader, x, 120, 0.3),
                std::string("shallow ") + shader);
            RequirePixel(image, x, 60, expected(shader, x, 60, 5),
                std::string("deep ") + shader);
        }
    }

    // Without r2_soft_water the depth does not matter. The core marks every
    // published frame in the same vector, and must not turn the setting on.
    soft = false;
    const ScreenshotImage hard = device.capture(draws_with_water("effects\\waterunderground"));
    for (const std::uint32_t y : {120U, 60U})
        RequirePixel(hard, 100, y, expected("effects\\waterunderground", 100, y, 0.3),
            "water without soft edges");
    soft = true;

    // R4 adds the sun shafts after the water, by the depth of the bottom.
    sun_color = 1.f;
    const ScreenshotImage clear = device.capture(draws_with_water("effects\\water"));
    shafts = 1.f;
    const ScreenshotImage hazy = device.capture(draws_with_water("effects\\water"));
    // The camera looks away from the sun.
    constexpr double Shafts = 0.2;
    Color bright = PixelColor(clear, 100, 120);
    for (double& channel : bright)
        channel += Shafts * (1 + Shafts / (1.7 * 1.7)) / (1 + Shafts);
    RequirePixel(hazy, 100, 120, bright, "sun shafts over water");
    sun_color = shafts = 0.f;

    // A distortion texture moves the bottom by one pixel.
    device.images.water_distortion = textures[5];
    const ScreenshotImage moved = device.capture(draws_with_water("effects\\waterunderground"));
    RequirePixel(moved, 159, 120, expected("effects\\waterunderground", 160, 120, 0.3),
        "the water did not refract its bottom");
    RequirePixel(moved, 150, 120, expected("effects\\waterunderground", 150, 120, 0.3),
        "refraction changed a uniform bottom");
    Require(!device.core.fatal_failed(), "water was fatal");
}

// The production graph against a CPU copy of R4 particle.vs and particle.ps.
void ParticlesBlendOverTheSceneLikeR4()
{
    struct
    {
        double fog_near = 1000.0, fog_far = 2000.0;
        bool soft = true;
    } settings;
    Device device;
    device.frame_setup = [&settings](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.fog_parameters = {static_cast<float>(settings.fog_near),
            static_cast<float>(settings.fog_far), 0, 0};
        frame.renderer_settings0[1] = settings.soft ? 1 : 0;
    };
    const std::uint32_t material =
        device.create_color_materials({{255, 255, 255, 255}}).front();
    // The opaque wall covers the left half at 10 m; the right half is sky.
    constexpr double WallDistance = 10.0;
    const Quad wall_quad = quad(-1, -1, 0, 1, WallDistance, 0xff80ff80, 0);
    const R5GameplayDrawInput wall = opaque(wall_quad, material);
    // Nearer than the fog, so that it stays opaque. Draw order is submission order.
    const Quad base = quad(-1, -1, 1, 1, 1.5, 0xff406080, r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Alpha));
    static constexpr Color Base = {64 / 255.0, 96 / 255.0, 128 / 255.0};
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
                r5_ordered_draw_flags(R5OrderedStream::Transparent, blends[band]) | (hud ? 1U : 0U)));
        }
        std::vector<R5GameplayDrawInput> draws = {wall, base.draw(material)};
        for (const Quad& particle : quads)
            draws.push_back(particle.draw(material));
        const ScreenshotImage image = device.capture(draws);
        for (std::size_t band = 0; band != blends.size(); ++band)
        {
            for (const bool over_wall : {true, false})
            {
                RequirePixel(image, over_wall ? 80 : 240,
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
    const Quad smoke = quad(-1, -1, 1, 1, 4.0, Argb, r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Alpha));
    const Quad fire = quad(-1, -1, 1, 1, 3.0, 0x40a04000, r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Add));
    constexpr Color Smoke = {204 / 255.0, 102 / 255.0, 51 / 255.0};
    constexpr Color Fire = {160 / 255.0, 64 / 255.0, 0};
    const auto add = [&](Color color) {
        for (std::size_t channel = 0; channel != 3; ++channel)
            color[channel] += Fire[channel];
        return color;
    };
    RequirePixel(device.capture(std::array{wall, base.draw(material),
        smoke.draw(material), fire.draw(material)}), 80, 90,
        add(Blend(Base, Smoke, 0.6)), "fire in front of smoke");
    RequirePixel(device.capture(std::array{wall, base.draw(material),
        fire.draw(material), smoke.draw(material)}), 80, 90,
        Blend(add(Base), Smoke, 0.6), "fire behind smoke");
    Require(!device.core.fatal_failed(), "blended particles were fatal");
}

// Recomputes R4's DX11 output on the CPU, following the r3 shaders of the game
// and the constants of xrRenderPC_R4. Nothing here is shared with R5.
namespace r4
{
using Color = std::array<float, 3>;

float saturate(float value) { return std::clamp(value, 0.f, 1.f); }

// r4_rendertarget.cpp: s_material, 128 texels for N.L, 256 for N.H, 4 slices.
// Returns the diffuse and the specular byte.
std::array<float, 2> material_texel(int x, int y, int slice)
{
    const float ld = static_cast<float>(x) / 127.f;
    const float ls = (static_cast<float>(y) / 255.f + 1e-6f) * std::pow(ld, 1.f / 32.f);
    float diffuse = ld;
    float specular = 0.f;
    if (slice == 0)
    {
        diffuse = std::pow(ld, .75f);
        specular = std::pow(ls, 16.f) * .5f;
    }
    else if (slice == 1)
    {
        diffuse = std::pow(ld, .9f);
        specular = std::pow(ls, 24.f);
    }
    else if (slice == 2)
        specular = std::pow(ls * 1.01f, 128.f);
    else
    {
        const float s0 = std::abs(1.f - std::abs(.05f * std::sin(33.f * ld) + ld - ls));
        const float s1 = std::abs(1.f - std::abs(.05f * std::cos(33.f * ld * ls) + ld - ls));
        const float s2 = std::abs(1.f - std::abs(ld - ls));
        specular = std::pow(std::max({s0, s1, s2}), 24.f) * std::pow(ld, 1.f / 7.f);
    }
    if (x == 127 && y == 255)
        diffuse = specular = 1.f;
    const auto byte = [](float value) {
        return std::clamp(std::floor(value * 255.5f), 0.f, 255.f) / 255.f;
    };
    return {byte(diffuse), byte(specular)};
}

// smp_material: linear, clamped in x and y, wrapped in z.
std::array<float, 2> material_sample(float cosine, float half_cosine, float material)
{
    const float x = std::clamp(cosine * 128.f - .5f, 0.f, 127.f);
    const float y = std::clamp(half_cosine * 256.f - .5f, 0.f, 255.f);
    const float z = material * 4.f - .5f;
    const int x0 = static_cast<int>(x);
    const int y0 = static_cast<int>(y);
    const int z0 = static_cast<int>(std::floor(z));
    std::array<float, 2> result;
    for (std::size_t channel = 0; channel != 2; ++channel)
    {
        const auto row = [&](int row_y, int slice) {
            const int wrapped = (slice + 4) % 4;
            return std::lerp(material_texel(x0, row_y, wrapped)[channel],
                material_texel(std::min(x0 + 1, 127), row_y, wrapped)[channel],
                x - static_cast<float>(x0));
        };
        const auto plane = [&](int slice) {
            return std::lerp(row(y0, slice), row(std::min(y0 + 1, 255), slice),
                y - static_cast<float>(y0));
        };
        result[channel] = std::lerp(plane(z0), plane(z0 + 1), z - static_cast<float>(z0));
    }
    return result;
}

float dot(const Color& left, const Color& right)
{
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}
Color normalize(const Color& vector)
{
    const float length = std::sqrt(dot(vector, vector));
    return {vector[0] / length, vector[1] / length, vector[2] / length};
}

// The normal of the test surfaces: up, as closely as 8 bits store it.
const Color Up = normalize({1.f / 255.f, 1.f, 1.f / 255.f});

// The normal of a bump map in the axes of a surface.
Color bumped(const std::array<Color, 3>& axes, const Color& bump)
{
    Color normal = {};
    for (std::size_t axis = 0; axis != 3; ++axis)
    {
        for (std::size_t channel = 0; channel != 3; ++channel)
            normal[channel] += axes[axis][channel] * bump[axis];
    }
    return normalize(normal);
}

// The tangent, binormal and normal that vertices have by default.
const std::array<Color, 3> Axes = {normalize({1.f, 1.f / 255.f, 1.f / 255.f}),
    normalize({1.f / 255.f, 1.f / 255.f, 1.f}), Up};

float unorm(float value)
{
    return std::round(value * 255.f) / 255.f;
}

// sload.h: the normal of a bump map and its error, in the axes of the surface.
// Without an error texture nothing was lost, which is exactly one half.
Color bump_normal(const std::array<float, 4>& bump, const Color& error)
{
    return {unorm(bump[3]) + unorm(error[0]) - 1.f, unorm(bump[2]) + unorm(error[1]) - 1.f,
        unorm(bump[1]) + unorm(error[2]) - 1.f};
}
Color bump_normal(const std::array<float, 4>& bump)
{
    return {unorm(bump[3]) - .5f, unorm(bump[2]) - .5f, unorm(bump[1]) - .5f};
}

struct Light
{
    Color position;
    float range = 0.f;
    Color color;
    // s_lmap of a spot times its shadow: rgb and specular strength.
    std::array<float, 4> beam = {1.f, 1.f, 1.f, 1.f};
};

struct Scene
{
    Color albedo = {.5f, .5f, .5f};
    Color normal = Up;
    // r4.h apply_lmaterial; negative stands for lod.ps, which writes 0.
    float thm_material = 1.f;
    float hemi = 1.f;
    // Output of the accum_emissive shader family: rgb and specular.
    float emissive = 0.f;
    float emissive_specular = 0.f;
    // def_gloss of the flat shaders.
    float gloss = 2.f / 255.f;
    float depth = .5f;
    // Environment values as the weather files state them.
    Color ambient = {};
    Color hemi_color = {};
    Color sun_color = {};
    Color sun_direction = {0.f, -1.f, 0.f};
    Color fog_color = {};
    float fog_near = 1000.f;
    float fog_far = 2000.f;
    Color environment = {};
    // What the reflected view direction finds in the same cube.
    Color reflection = {};
    float rain = 0.f;
    Color sky = {};
    Color sky_color = {};
    std::vector<Light> lights;
    // s_tonemap. It is 1 once r2_tonemap off has settled.
    float exposure = 1.f;
};

// u_diffuse2s with the default r2_gloss_min 0 and r2_gloss_factor 4.
float specular_strength(const Color& color)
{
    const float value = (color[0] + color[1] + color[2]) / 3.f;
    return 4.f * (value < 1.f ? std::pow(value, 2.f / 3.f) : value);
}

// common_functions.h tonemap(), after its multiplication by the scale.
float tonemap_unclamped(float color)
{
    return color * (1.f + color / (1.7f * 1.7f)) / (color + 1.f);
}
float tonemap(float color) { return saturate(tonemap_unclamped(color)); }

// sky2.vs and sky2.ps.
Color sky(const Color& texel, const Color& vertex_color, float exposure = 1.f)
{
    Color result;
    for (std::size_t channel = 0; channel != 3; ++channel)
        result[channel] = tonemap(texel[channel] * vertex_color[channel] * 1.7f * exposure);
    return result;
}

// Material coordinate and hemisphere after gbuf_pack_hemi_mtl and back.
float unpacked_material(float thm_material)
{
    const float coordinate = thm_material < 0.f ? 0.f : (thm_material + .5f) / 4.f;
    const auto packed = static_cast<unsigned>(coordinate / 1.333333333f * 31.f);
    return static_cast<float>(packed & 31u) / 31.f * 1.333333333f;
}

// The accumulator passes, hmodel.h, and the light of combine_1.ps, for the camera
// at 0.
Color radiance(const Scene& scene, const Color& position)
{
    const float material = unpacked_material(scene.thm_material);
    const Color to_viewer = normalize({-position[0], -position[1], -position[2]});
    // rgb and specular.
    std::array<float, 4> accumulator = {};
    const auto accumulate = [&](const Color& color, const Color& to_light, float attenuation,
                                const std::array<float, 4>& beam = {1.f, 1.f, 1.f, 1.f}) {
        const Color light = normalize(to_light);
        const Color half = normalize({light[0] + to_viewer[0], light[1] + to_viewer[1],
            light[2] + to_viewer[2]});
        const auto [diffuse, specular] =
            material_sample(dot(light, scene.normal), dot(half, scene.normal), material);
        for (std::size_t channel = 0; channel != 3; ++channel)
            accumulator[channel] += color[channel] * diffuse * attenuation * beam[channel];
        accumulator[3] += specular_strength(color) * specular * attenuation * beam[3];
    };
    accumulate(scene.sun_color, {-scene.sun_direction[0], -scene.sun_direction[1],
        -scene.sun_direction[2]}, 1.f);
    if (scene.emissive != 0.f)
        accumulator = {scene.emissive, scene.emissive, scene.emissive, scene.emissive_specular};
    for (const Light& light : scene.lights)
    {
        const Color to_light = {light.position[0] - position[0],
            light.position[1] - position[1], light.position[2] - position[2]};
        const float range = light.range * .95f;
        accumulate(light.color, to_light,
            saturate(1.f - dot(to_light, to_light) / (range * range)), light.beam);
    }

    // dot(reflect(-V, N), -V) is 1 - 2 (N.V)^2.
    const float facing = dot(to_viewer, scene.normal);
    const auto [sky_diffuse, sky_specular] = material_sample(
        std::floor(scene.hemi * 255.9f) / 254.8f, 1.f - facing * facing, material);
    Color result;
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        const float environment = scene.hemi_color[channel] * 4.f * scene.environment[channel];
        const float reflection = scene.hemi_color[channel] * 4.f * scene.reflection[channel];
        const float light = accumulator[channel] + environment * environment * sky_diffuse +
            std::max(scene.ambient[channel] * 2.f, .001f);
        const float wet = reflection * reflection * sky_specular *
            (scene.gloss + scene.rain * .25f) * (1.f - sky_diffuse) * 15.f * (scene.rain * 2.f);
        const float color = scene.albedo[channel] * light;
        result[channel] = color + scene.gloss * accumulator[3] * accumulator[channel] +
            wet * color;
    }
    return result;
}

// The rest of combine_1.ps: fog, tone curve, and the blend over the sky.
Color surface(const Scene& scene, const Color& position)
{
    Color result = radiance(scene, position);
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        const float fog = saturate((std::sqrt(dot(position, position)) - scene.fog_near) /
            (scene.fog_far - scene.fog_near));
        result[channel] = std::lerp(
            tonemap(std::lerp(result[channel], scene.fog_color[channel], fog) * scene.exposure),
            sky(scene.sky, scene.sky_color, scene.exposure)[channel], fog * fog);
    }
    return result;
}

float unorm8(float value) { return std::round(saturate(value) * 255.f) / 255.f; }

struct Rain
{
    float density = 1.f;
    // shadow_rain, 1 below the open sky.
    float open = 1.f;
    float time = 0.f;
    // The alpha and blue channels of s_water, by slice.
    std::array<std::array<float, 2>, 16> splashes = {};
    // The red and green channels of s_waterFall, by row.
    std::array<std::array<float, 2>, 4> flow = {};
};

// rain_patch_normal.ps, rain_apply_normal.ps, and rain_apply_gloss.ps with the
// blending of dx10RainBlender.cpp, for the camera at 0.
void make_wet(Scene& scene, const Color& position, float view_depth, const Rain& rain)
{
    const auto smoothstep = [](float low, float high, float value) {
        const float t = saturate((value - low) / (high - low));
        return t * t * (3.f - 2.f * t);
    };
    const auto linear = [](const auto& texels, float coordinate) {
        const int count = static_cast<int>(texels.size());
        const float texel = (coordinate - std::floor(coordinate)) * count - .5f;
        const int first = static_cast<int>(std::floor(texel));
        const auto& low = texels[(first + count) % count];
        const auto& high = texels[(first + 1) % count];
        return std::array{std::lerp(unorm8(low[0]), unorm8(high[0]), texel - first),
            std::lerp(unorm8(low[1]), unorm8(high[1]), texel - first)};
    };
    const Color normal = scene.normal;
    const float falloff = 1.f - smoothstep(5.f, 25.f, view_depth);
    float s = rain.open * falloff * falloff * rain.density * saturate(normal[1] * 10.f + 5.5f);
    const float up = std::max(0.f, normal[1]);
    const auto [alpha, blue] = linear(rain.splashes, rain.time);
    const Color splash = {(alpha - .5f) * 6.f, .1f, (blue - .5f) * 6.f};
    // Both walls read the same height.
    const auto [red, green] = linear(rain.flow, position[1] / 2.f +
        rain.time * .1f * std::ceil(10.f * (1.f - up)) * .3f);
    const Color fall = {(red - .5f) * 2.f * .4f, .1f, (green - .5f) * 2.f * .4f};
    const float bump = s * smoothstep(.8f, .9f, std::sqrt(dot(position, position)));
    const Color fall_x = {fall[1], fall[0], fall[2]};
    const Color fall_z = {fall[2], fall[0], fall[1]};
    for (std::size_t axis = 0; axis != 3; ++axis)
    {
        scene.normal[axis] = normal[axis] + bump * (splash[axis] * up +
            fall_x[axis] * std::abs(normal[0]) + fall_z[axis] * std::abs(normal[2]));
    }
    scene.normal = normalize(scene.normal);
    s *= dot(scene.albedo, {.33f, .33f, .33f});
    // The 8-bit target clamps the factor and the sum.
    for (float& channel : scene.albedo)
        channel *= saturate(1.f - std::sqrt(s) + rain.density / 2.f);
    scene.gloss = saturate(scene.gloss + s);
}

// phase_bloom and phase_luminance for an image area of one color: rt_Generic_1
// and rt_Bloom_1 are 8-bit, bloom_build doubles, and def_hdr is 9.
float luminance(const Color& bright)
{
    constexpr Color weights = {.2125f, .7154f, .0721f};
    float result = 0.f;
    for (std::size_t channel = 0; channel != 3; ++channel)
        result += unorm8(unorm8(bright[channel]) * 2.f) * weights[channel] * 9.f;
    return result;
}

// The two luminance targets that R4 swaps every frame.
struct Exposure
{
    float applied = 127.f / 255.f;
    float latest = 127.f / 255.f;

    // bloom_luminance_3.ps with MiddleGray, and the swap in phase_combine.
    void adapt(float luminance, const std::array<float, 4>& middle_gray)
    {
        applied = latest;
        latest = std::lerp(latest, middle_gray[0] /
            (luminance * middle_gray[1] + middle_gray[2]), middle_gray[3]);
    }
};
} // namespace r4

constexpr std::array<float, 16> IdentityMatrix = {
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

struct Pixel
{
    std::uint32_t x = Window.pixel_extent.width / 2;
    std::uint32_t y = Window.pixel_extent.height / 2;

    // World position with an identity view-projection and the camera at 0.
    r4::Color position(float depth) const
    {
        return {(static_cast<float>(x) + .5f) / Window.pixel_extent.width * 2.f - 1.f,
            (static_cast<float>(y) + .5f) / Window.pixel_extent.height * 2.f - 1.f, depth};
    }
};

std::byte Unorm(float value)
{
    return static_cast<std::byte>(std::lround(value * 255.f));
}

// The colors of a whole frame, from 0 to 1.
struct Image
{
    static constexpr int Width = 320, Height = 180;
    std::vector<std::array<float, 4>> pixels =
        std::vector<std::array<float, 4>>(std::size_t{Width} * Height);
    std::array<float, 4>& at(int x, int y)
    {
        return pixels[std::clamp(y, 0, Height - 1) * Width + std::clamp(x, 0, Width - 1)];
    }
    const std::array<float, 4>& at(int x, int y) const
    {
        return const_cast<Image*>(this)->at(x, y);
    }
};

// Renders frames of the production graph and compares one pixel of the
// swapchain with the 8-bit value that R4 writes.
struct ColorDevice : Device
{
    using Device::Device;

    // Each row of a face gets one color.
    TextureHandle create_texture(const std::vector<std::array<float, 4>>& rows, bool cube = false)
    {
        const auto size = static_cast<std::uint32_t>(rows.size());
        const std::uint32_t layers = cube ? 6 : 1;
        const TextureHandle texture = core.reserve_sampled_image({
            .format = TextureFormat::Rgba8Unorm, .width = size, .height = size,
            .mip_levels = 1, .array_layers = layers, .cube = cube});
        R5PreparedSampledImage image;
        image.width = size;
        image.height = size;
        image.mip_levels = 1;
        image.array_layers = layers;
        image.cube = cube;
        for (std::uint32_t layer = 0; layer != layers; ++layer)
        {
            image.subresources.push_back({.array_layer = layer, .width = size, .height = size,
                .data_offset = image.data.size(), .data_size = std::size_t{4} * size * size});
            for (const auto& row : rows)
            {
                for (std::uint32_t column = 0; column != size; ++column)
                {
                    for (const float channel : row)
                        image.data.push_back(Unorm(channel));
                }
            }
        }
        Require(core.enqueue_sampled_image(texture, std::move(image)),
            "texture upload was not queued");
        return texture;
    }

    TextureHandle create_solid(const r4::Color& color, bool cube = false, float alpha = 1.f)
    {
        return create_texture({{color[0], color[1], color[2], alpha}}, cube);
    }

    // Applies the conversions of R5RenderInterface to weather values.
    void set_environment(const r4::Scene& source)
    {
        frame = {};
        frame.view_projection = IdentityMatrix;
        Require(store_r5_gameplay_inverse_matrix(
                    IdentityMatrix.data(), frame.inverse_view_projection),
            "identity matrix was not inverted");
        frame.resolution_and_inverse = {320.f, 180.f, 1.f / 320.f, 1.f / 180.f};
        frame.fog_parameters = {source.fog_near, source.fog_far, 0.f, 1000.f};
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            frame.fog_color[channel] = source.fog_color[channel];
            frame.environment_ambient[channel] =
                std::max(source.ambient[channel] * 2.f, .001f);
            frame.environment_hemi[channel] = source.hemi_color[channel] * 4.f;
            frame.sun_color[channel] = source.sun_color[channel];
            frame.sun_direction[channel] = source.sun_direction[channel];
            frame.sky_color_and_weight[channel] = source.sky_color[channel];
        }
        frame.environment_ambient[3] = PdaDisplayFactor;
        frame.sun_color[3] = r4::specular_strength(source.sun_color);
        frame.rain_color_and_density[3] = source.rain;
        lights.clear();
        for (const r4::Light& light : source.lights)
        {
            R5GpuLightRecord record;
            record.position_and_range = {light.position[0], light.position[1],
                light.position[2], light.range};
            record.color_and_specular = {light.color[0], light.color[1], light.color[2],
                r4::specular_strength(light.color)};
            record.type = static_cast<std::uint32_t>(FrameLightType::Point);
            lights.push_back(record);
        }
        frame.renderer_settings0[0] = static_cast<std::uint32_t>(lights.size());
        images.environment_textures.fill(create_solid(source.environment, true));
        images.sky_textures.fill(create_solid(source.sky, true));
    }

    // Covers the frame with a triangle in front of the camera.
    void add_draw(SampledOpaqueMaterialHandle material, float depth,
        std::uint32_t normal_hemi, R5GameplayShaderFamily family, std::uint32_t flags = 0,
        const std::array<std::array<float, 2>, 3>& corners = {{{-1, -1}, {3, -1}, {-1, 3}}})
    {
        Require(valid_handle_value(material), "material was not created");
        std::array<R5CanonicalVertex, 3>& vertices = triangles.emplace_back();
        for (std::size_t corner = 0; corner != vertices.size(); ++corner)
        {
            vertices[corner].position = {corners[corner][0], corners[corner][1], depth};
            vertices[corner].normal_hemi = normal_hemi;
            vertices[corner].uv0 = uv;
        }
        // Both windings, so that face culling does not matter. Ordered draws are
        // not culled and would blend twice.
        static constexpr std::array<std::uint32_t, 6> both = {0, 1, 2, 0, 2, 1};
        const std::span indices = std::span(both).first(
            r5_draw_stream(flags) != R5OrderedStream::None ? 3 : both.size());
        R5GameplayDrawInput draw;
        draw.material_index = material.slot;
        draw.world = IdentityMatrix;
        draw.previous_world = IdentityMatrix;
        draw.index_count = static_cast<std::uint32_t>(indices.size());
        draw.family = family;
        draw.dynamic_canonical_vertices = vertices;
        draw.dynamic_indices = indices;
        draw.flags = flags;
        draws.push_back(draw);
    }

    // A surface that faces up, with its hemisphere in the vertices.
    static std::uint32_t normal_hemi(float hemi)
    {
        return 0x0080ff80u | std::to_integer<std::uint32_t>(Unorm(hemi)) << 24;
    }

    void set_surface(const r4::Scene& source)
    {
        R4SurfaceLighting lighting;
        lighting.thm_material = std::max(source.thm_material, 0.f);
        // The device resolves the PDA factor from the frame.
        lighting.emissive_light =
            source.emissive == PdaDisplayFactor ? -1.f : source.emissive;
        const SampledOpaqueMaterialHandle material = core.create_sampled_opaque_material(
            create_solid(source.albedo), {}, source.thm_material < 0.f ?
                R4MaterialRecipe::Lod : R4MaterialRecipe::Opaque, {}, lighting);
        draws.clear();
        add_draw(material, source.depth, normal_hemi(source.hemi),
            R5GameplayShaderFamily::RigidOpaque);
    }

    ScreenshotImage render_image()
    {
        RequireStatus(core.begin_frame(window), Status::Success, "frame did not begin");
        Require(core.request_screenshot(), "screenshot was not queued");
        if (world)
        {
            std::string diagnostics;
            Require(rebuild_r5_gameplay_scene_snapshot(draws, scene, diagnostics), diagnostics);
            scene.skins = skins;
            scene.wet_cell.reset();
            if (wet)
            {
                scene.wet_cell = wet_map.advance(0.f, 0.f, core.gameplay_frames_drawn());
                store_r4_wet_surfaces(*wet, wet_map, scene.wet_cell, frame);
            }
            scene.frame = frame;
            scene.frame.rain_simulation = {1,
                static_cast<std::uint32_t>(scene.draws.size()), rain_splash.slot,
                rain_splash_indices};
            scene.lights = lights;
            scene.sun_shadow = sun_shadow;
            scene.local_shadows = local_shadows;
            scene.grass_blades = grass_blades;
            scene.grass_batches = grass_batches;
            scene.frame.renderer_settings1[3] = shadow_maps;
            Require(core.publish_gameplay_scene(scene, images), "gameplay scene was rejected");
        }
        if (pda)
        {
            Require(core.record_ui_draw(*pda), "PDA draw was rejected");
            core.capture_ui();
        }
        if (replays_pda)
            core.replay_captured_ui();
        if (ui)
            Require(core.record_ui_draw(*ui), "UI draw was rejected");
        RequireStatus(core.end_frame(), Status::Success, "frame did not end");
        ScreenshotImage image;
        Require(core.take_screenshot_result(image) == ScreenshotReadbackResult::Captured,
            "the frame was not captured");
        return image;
    }

    Image render_colors()
    {
        const ScreenshotImage image = render_image();
        const bool bgra = image.format == ScreenshotPixelFormat::Bgra8;
        Image result;
        for (std::size_t index = 0; index != result.pixels.size(); ++index)
        {
            for (std::size_t channel = 0; channel != 3; ++channel)
                result.pixels[index][channel] =
                    image.pixels[index * 4 + (bgra ? 2 - channel : channel)] / 255.f;
        }
        return result;
    }

    // Renders one frame and returns the color of a pixel.
    std::array<int, 3> render_pixel(const Pixel& pixel)
    {
        const ScreenshotImage image = render_image();
        const std::uint8_t* bytes =
            image.pixels.data() + (std::size_t{pixel.y} * image.extent.width + pixel.x) * 4;
        const bool bgra = image.format == ScreenshotPixelFormat::Bgra8;
        return {bytes[bgra ? 2 : 0], bytes[1], bytes[bgra ? 0 : 2]};
    }

    // R4 rounds in its 8-bit light buffer and backbuffer.
    static bool matches(const std::array<int, 3>& actual, const r4::Color& color)
    {
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            if (std::abs(static_cast<float>(actual[channel]) - color[channel] * 255.f) > 1.6f)
                return false;
        }
        return true;
    }

    // Textures stream in, so the pixel may need some frames to settle.
    void expect(const std::string& name, const Pixel& pixel, const r4::Color& color)
    {
        std::array<int, 3> actual = {};
        for (int attempt = 0; attempt != 200; ++attempt)
        {
            actual = render_pixel(pixel);
            if (matches(actual, color))
            {
                Log.write(name + ": matches R4 " + describe(color));
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        Fail(name + ": R4 writes " + describe(color) + ", R5 wrote " +
            std::to_string(actual[0]) + " " + std::to_string(actual[1]) + " " +
            std::to_string(actual[2]));
    }

    static std::string describe(const r4::Color& color)
    {
        std::string text;
        for (const float channel : color)
            text += std::to_string(channel * 255.f) + " ";
        return text;
    }

    static constexpr float PdaDisplayFactor = .7f;
    R5GpuFrameData frame;
    R5GpuSunShadowData sun_shadow;
    std::vector<R5GpuLightRecord> lights;
    std::vector<R5GpuLocalShadowRecord> local_shadows;
    std::uint32_t shadow_maps = 0;
    // The rain on surfaces, around a camera at 0.
    std::optional<R5WetSurfaces> wet;
    MeshHandle rain_splash = {.slot = R5GameplayInvalidIndex};
    std::uint32_t rain_splash_indices = 0;
    R5WetMap wet_map;
    std::vector<R5GpuGrassBlade> grass_blades;
    std::vector<R5SceneGrassBatch> grass_batches;
    std::vector<R5GpuSkinMatrix> skins;
    R5GameplayEnvironmentImages images;
    std::array<float, 2> uv = {};
    // The draws refer to these, so they must not move.
    std::list<std::array<R5CanonicalVertex, 3>> triangles;
    std::vector<R5GameplayDrawInput> draws;
    const UiDraw* ui = nullptr;
    // UI that the game draws into the 3D PDA.
    const UiDraw* pda = nullptr;
    bool replays_pda = false;
    bool world = true;
};

r4::Scene DaylightScene()
{
    r4::Scene scene;
    scene.albedo = {.6f, .4f, .2f};
    scene.hemi = .6f;
    scene.ambient = {.05f, .06f, .08f};
    scene.hemi_color = {.2f, .25f, .3f};
    scene.environment = {.8f, .7f, .6f};
    scene.reflection = scene.environment;
    scene.sun_color = {.9f, .8f, .6f};
    scene.sun_direction = {0.f, -.6f, .8f};
    return scene;
}

void LitSurfacesMatchR4()
{
    ColorDevice device;
    const Pixel pixel;
    const auto check = [&](const std::string& name, const r4::Scene& scene) {
        device.set_environment(scene);
        device.set_surface(scene);
        device.expect(name, pixel, r4::surface(scene, pixel.position(scene.depth)));
    };
    check("sun, hemisphere and ambient", DaylightScene());

    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    scene.hemi = .15f;
    check("dark interior", scene);
    scene.hemi = 0.f;
    scene.ambient = {};
    scene.albedo = {1.f, 1.f, 1.f};
    check("minimum ambient", scene);

    for (const float material : {0.f, 2.f, 3.f, -1.f})
    {
        scene = DaylightScene();
        scene.thm_material = material;
        check("material " + std::to_string(material), scene);
    }

    scene = DaylightScene();
    scene.sun_color = {};
    scene.lights = {{{.1f, .6f, .9f}, 1.2f, {1.f, .7f, .3f}},
        {{-.5f, .3f, .5f}, .8f, {.2f, .4f, 1.f}}};
    check("local lights", scene);
    // Inside the light's range but beyond the 95% where R4 stops attenuating.
    scene.lights = {{{0.f, .97f, .5f}, 1.f, {9.f, 9.f, 9.f}}};
    check("edge of a local light", scene);

    scene = DaylightScene();
    scene.albedo = {.3f, .2f, .1f};
    scene.emissive = 16.f;
    scene.emissive_specular = 16.f;
    check("selflight", scene);
    scene.emissive_specular = 0.f;
    scene.emissive = 1.f;
    check("selflightl", scene);
    scene.emissive = ColorDevice::PdaDisplayFactor;
    check("selflight_det", scene);

    scene = DaylightScene();
    scene.fog_color = {.5f, .55f, .6f};
    scene.fog_near = .1f;
    scene.fog_far = .8f;
    scene.sky = {.9f, .5f, .3f};
    scene.sky_color = {.8f, .8f, .9f};
    check("fog over the sky", scene);
}

// Highlights, which depend on the viewer: the sun and a lamp mirrored towards the
// camera, then the sky mirrored by a wet surface.
void HighlightsMatchR4()
{
    ColorDevice device;
    // Above the center, so that the camera looks down on the surface.
    Pixel pixel{160, 58};
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {0.f, -.6f, -.8f};
    scene.gloss = .4f;
    scene.albedo = {.2f, .2f, .2f};
    R4MaterialTextures textures;
    textures.handles.fill(device.create_solid({1.f, 1.f, 1.f}));
    for (std::size_t layer = 5; layer != 9; ++layer)
        textures.handles[layer] = device.create_solid({scene.gloss, 1.f, .5f}, false, .5f);
    // deffer_impl_flat.ps halves the last axis.
    scene.normal = r4::bumped(r4::Axes, {r4::unorm(.5f) - .5f, r4::unorm(.5f) - .5f, .25f});
    TextureHandle environment;
    const auto check = [&](const std::string& name) {
        device.set_environment(scene);
        if (valid_handle_value(environment))
            device.images.environment_textures.fill(environment);
        R4SurfaceLighting lighting;
        lighting.thm_material = scene.thm_material;
        device.draws.clear();
        device.add_draw(device.core.create_sampled_opaque_material(
                device.create_solid({scene.albedo[0] / 2.f, scene.albedo[1] / 2.f,
                    scene.albedo[2] / 2.f}, false, scene.hemi), {},
                R4MaterialRecipe::Terrain, textures, lighting),
            scene.depth, ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque,
            R5GameplayDrawNear);
        device.expect(name, pixel, r4::surface(scene, pixel.position(scene.depth)));
    };
    for (const float material : {0.f, 1.f, 2.f, 3.f})
    {
        scene.thm_material = material;
        check("sun highlight on material " + std::to_string(material));
    }
    scene.thm_material = 1.f;
    // The accumulator adds color and specular strength separately, so each light
    // also brightens the highlight of the other.
    scene.sun_color = {.2f, .2f, .3f};
    scene.lights = {{{.1f, .1f, 1.1f}, 1.5f, {.4f, .2f, .1f}}};
    check("sun and lamp highlights");

    // hmodel.h: the reflected direction, scaled onto the cube with y remapped.
    // Near the horizon the sky highlight is strong, and off the center the
    // scaling onto the cube matters.
    pixel = {220, 80};
    scene.lights.clear();
    scene.rain = .8f;
    scene.hemi = .3f;
    const std::vector<std::array<float, 4>> rows = {{.2f, .4f, .6f, 1.f}, {.4f, .8f, .2f, 1.f},
        {.8f, .6f, .4f, 1.f}, {1.f, .2f, .8f, 1.f}};
    const auto row_at = [&](float t) {
        const float row = t * 4.f - .5f;
        const auto first = static_cast<std::size_t>(row);
        r4::Color color;
        for (std::size_t channel = 0; channel != 3; ++channel)
            color[channel] = std::lerp(rows[first][channel], rows[first + 1][channel],
                row - static_cast<float>(first));
        return color;
    };
    // The surface looks at the middle of the +Y face, the reflection at +Z.
    scene.environment = row_at(.5f);
    const r4::Color view = pixel.position(scene.depth);
    const float facing = r4::dot(view, scene.normal);
    r4::Color reflected;
    for (std::size_t axis = 0; axis != 3; ++axis)
        reflected[axis] = view[axis] - 2.f * facing * scene.normal[axis];
    scene.reflection = row_at((1.f - (reflected[1] / reflected[2] * 2.f - 1.f)) / 2.f);
    environment = device.create_texture(rows, true);
    check("wet reflection");
}

using Vector = std::array<double, 3>;

double Dot(const Vector& left, const Vector& right)
{
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

Vector Normalize(const Vector& vector)
{
    const double length = std::sqrt(Dot(vector, vector));
    return {vector[0] / length, vector[1] / length, vector[2] / length};
}

// What a vertex shader computes from the view direction, interpolated over the
// two triangles of a quad in clip space.
template <typename Function>
Vector Interpolate(const std::array<double, 4>& rectangle, double x, double y, Function&& vertex)
{
    const auto& [left, top, right, bottom] = rectangle;
    const double u = (x - left) / (right - left), v = (y - top) / (bottom - top);
    const std::array<double, 4> weights = u + v < 1 ?
        std::array<double, 4>{1 - u - v, u, v, 0} :
        std::array<double, 4>{0, 1 - v, 1 - u, u + v - 1};
    Vector result = {};
    for (std::size_t corner = 0; corner != 4; ++corner)
    {
        const Vector value = vertex(Normalize(
            {corner % 2 ? right : left, corner / 2 ? bottom : top, 1.0}));
        for (std::size_t axis = 0; axis != 3; ++axis)
            result[axis] += weights[corner] * value[axis];
    }
    return result;
}

// The production graph against a CPU copy of the R4 shaders that draw glass and
// the other blended surfaces.
void TransparentSurfacesMatchR4()
{
    ColorDevice device;
    R5GameplayEnvironmentImages& images = device.Device::images;
    constexpr Color Hemi = {.2, .3, .4}, Sun = {.5, .45, .3}, Ambient = {.05, .06, .07},
        Fog = {.6, .5, .7}, Baked = {40 / 255.0, 50 / 255.0, 60 / 255.0};
    constexpr Vector SunDirection = {.36, -.48, .8};
    constexpr double FogNear = 4, FogFar = 24;
    // L_material.xy, from CROS_impl.
    constexpr float ObjectSky = .6f, ObjectSun = .3f;
    std::array<float, 2> sight = {};
    device.frame_setup = [&](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.environment_ambient = {.4f, .5f, .3f, 1};
        frame.fog_parameters = {FogNear, FogFar, 0, 0};
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            frame.sun_direction[channel] = static_cast<float>(SunDirection[channel]);
            frame.fog_color[channel] = static_cast<float>(Fog[channel]);
            frame.forward_ambient_and_water[channel] = static_cast<float>(Ambient[channel]);
            frame.forward_hemi[channel] = static_cast<float>(Hemi[channel]);
            frame.forward_sun[channel] = static_cast<float>(Sun[channel]);
        }
        frame.forward_hemi[3] = sight[0];
        frame.forward_sun[3] = sight[1];
    };

    // Each cube has other colors, and its faces get darker towards the ground.
    using Rows = std::vector<std::array<float, 4>>;
    const std::array<Rows, 4> cubes = {{
        {{.9f, .2f, .3f, 1}, {.7f, .1f, .2f, 1}, {.4f, .1f, .1f, 1}, {.1f, 0, 0, 1}},
        {{.2f, .9f, .3f, 1}, {.1f, .7f, .2f, 1}, {.1f, .4f, .1f, 1}, {0, .1f, 0, 1}},
        {{.2f, .3f, .9f, 1}, {.1f, .2f, .7f, 1}, {.1f, .1f, .4f, 1}, {0, 0, .1f, 1}},
        {{.9f, .8f, .1f, 1}, {.7f, .6f, .1f, 1}, {.4f, .3f, .1f, 1}, {.1f, .1f, 0, 1}}}};
    images.environment_textures.fill(device.create_texture(cubes[0], true));
    for (std::size_t cube = 0; cube != images.reflections.size(); ++cube)
        images.reflections[cube] = device.create_texture(cubes[cube + 1], true);
    const auto cube_color = [&cubes](std::size_t cube, const Vector& direction) {
        // The vertical texture coordinate of the face that the direction meets.
        const double side = std::max(std::abs(direction[0]), std::abs(direction[2]));
        const double v = side > std::abs(direction[1]) ? -direction[1] / side :
            direction[2] / direction[1];
        const double row = v * 2 + 1.5;
        Require(row >= 0 && row <= 3, "the test does not filter across an edge of the cube");
        const auto first = std::min(static_cast<std::size_t>(row), std::size_t{2});
        Color color;
        for (std::size_t channel = 0; channel != 3; ++channel)
            color[channel] = std::lerp(double{cubes[cube][first][channel]},
                double{cubes[cube][first + 1][channel]}, row - static_cast<double>(first));
        return color;
    };

    constexpr r4::Color Base = {.8f, .5f, .3f};
    constexpr double BaseAlpha = .6, HemiLightmap = .7, SunLightmap = .4;
    constexpr r4::Color LightLightmap = {.2f, .1f, .3f};
    const TextureHandle base = device.create_solid(Base, false, BaseAlpha);
    const TextureHandle hemi_lightmap = device.create_solid({1, 0, 1}, false, HemiLightmap);
    R4MaterialTextures textures;
    TextureHandle& light = textures.handles[static_cast<std::size_t>(R4SurfaceTexture::Light)];
    light = device.create_solid(LightLightmap, false, SunLightmap);
    const std::uint32_t glass = device.Device::create_material(base).slot;
    const SampledOpaqueMaterialHandle lightmapped = device.core.create_sampled_opaque_material(
        base, hemi_lightmap, R4MaterialRecipe::Opaque, textures);
    Require(valid_handle_value(lightmapped), "lightmapped material was not created");
    Rows dot_rows(512, {1.f, .2f, .1f, .8f});
    std::fill(dot_rows.begin() + 256, dot_rows.end(), std::array<float, 4>{.1f, .9f, .2f, .5f});
    const std::uint32_t dot = device.Device::create_material(device.create_texture(dot_rows)).slot;

    // A tilted normal, so that a wrong component shows. D3DCOLOR keeps x high;
    // the pulled vertex keeps it low.
    constexpr std::array<int, 3> PackedNormal = {0xa0, 0x90, 0x18};
    constexpr int VertexHemi = 0xc0;
    constexpr std::uint32_t D3dNormal = 0xc0a09018, PulledNormal = 0xc01890a0;
    const Vector normal = Normalize({PackedNormal[0] / 127.5 - 1, PackedNormal[1] / 127.5 - 1,
        PackedNormal[2] / 127.5 - 1});
    constexpr double Distance = 9.0;

    struct Surface
    {
        const char* shader;
        std::size_t cube = 0;
    };
    constexpr std::array<Surface, 12> surfaces = {{{"models\\transparent"}, {"models\\window", 1},
        {"models\\xwindows", 2}, {"def_shaders\\def_trans_v"}, {"def_shaders\\def_trans"},
        {"def_shaders\\def_refl_trans", 3}, {"models\\lightplanes"}, {"models\\pautina"},
        {"effects\\lightplanes"}, {"models\\xanomaly"}, {"models\\xdistort"},
        {"models\\lfo_light_dot_weapons_old"}}};
    constexpr double Width = 2.0 / surfaces.size();
    const auto left_of = [](std::size_t index) { return -1 + Width * static_cast<double>(index); };

    // Level geometry comes from a static mesh: a color or lightmap coordinates.
    std::array<VertexDeferredStaticLmh, 4> vertices;
    constexpr std::array<std::uint32_t, 12> both_windings = {0, 1, 2, 2, 1, 3, 2, 1, 0, 3, 1, 2};
    for (std::size_t corner = 0; corner != 4; ++corner)
    {
        VertexDeferredStaticLmh& vertex = vertices[corner];
        const float x = corner % 2 ? static_cast<float>(Width) : 0.f;
        std::ranges::copy(std::array{x, corner / 2 ? 1.f : -1.f, 1.f}, vertex.position);
        vertex.normal = D3dNormal;
        constexpr std::uint32_t color = 0x8028323c;
        std::memcpy(vertex.lightmap_hemi, &color, sizeof(color));
    }
    const MeshHandle mesh = device.core.create_static_mesh(make_static_mesh_data(vertices.data(),
        vertices.size(), both_windings.data(), both_windings.size()));
    Require(valid_handle_value(mesh), "the level mesh was not created");

    const Quad wall_quad = quad(-1, -1, 1, 1, 12, 0xff80ff80, 0);
    const R5GameplayDrawInput wall = opaque(wall_quad, glass);
    const auto draw_surfaces = [&](bool reversed, std::list<Quad>& quads) {
        std::vector<R5GameplayDrawInput> draws = {wall};
        for (std::size_t index = 0; index != surfaces.size(); ++index)
        {
            const std::uint32_t flags = r5_ordered_shader_flags(surfaces[index].shader);
            const double left = left_of(index);
            if (r5_needs_baked_light(flags))
            {
                R5GameplayDrawInput draw = Device::draw(mesh.slot,
                    surfaces[index].shader == std::string_view("def_shaders\\def_trans_v") ?
                        glass : lightmapped.slot);
                constexpr float distance = static_cast<float>(Distance);
                draw.world = {distance, 0, 0, 0, 0, distance, 0, 0, 0, 0, distance, 0,
                    static_cast<float>(left) * distance, 0, 0, 1};
                draw.first_index = reversed ? 6 : 0;
                draw.index_count = 6;
                draw.flags = flags;
                draws.push_back(draw);
                continue;
            }
            const Quad& surface = quads.emplace_back(
                quad(left, -1, left + Width, 1, Distance, PulledNormal, flags));
            draws.push_back(surface.draw(glass));
            draws.back().vegetation_color_scale[3] = ObjectSky;
            draws.back().vegetation_color_bias[3] = ObjectSun;
            if (reversed)
                draws.back().dynamic_indices = std::span(both_windings).last(6);
        }
        return draws;
    };
    const auto all_ready = [&] {
        for (const TextureHandle texture : {base, hemi_lightmap, light,
                 images.environment_textures[0], images.reflections[0], images.reflections[1],
                 images.reflections[2]})
        {
            if (!device.core.sampled_image_ready(texture))
                return false;
        }
        return true;
    };
    std::list<Quad> quads;
    const std::vector<R5GameplayDrawInput> front = draw_surfaces(false, quads);
    // The exposure also needs some frames to reach 1.
    for (int frame = 0; frame != 500 && (frame < 8 || !all_ready()); ++frame)
        device.render(front);
    Require(all_ready(), "the textures did not arrive");
    const ScreenshotImage dry = device.capture(std::array{wall});
    // The opaque pass must agree on which side of a triangle is the front.
    R5GameplayDrawInput front_wall = wall;
    front_wall.dynamic_indices = std::span(both_windings).first(6);
    front_wall.index_count = 6;
    RequirePixel(device.capture(std::array{front_wall}), 80, 90, PixelColor(dry, 80, 90),
        "the opaque pass culls the front of these quads");

    const auto expected = [&](std::size_t index, std::uint32_t pixel_x, std::uint32_t pixel_y) {
        const std::string_view shader = surfaces[index].shader;
        const double x = (pixel_x + .5) / 160 - 1, y = (pixel_y + .5) / 90 - 1;
        const bool level = shader.starts_with("def_shaders");
        const Vector shaded = level ? Vector{normal[2], normal[1], normal[0]} : normal;
        const std::array<double, 4> rectangle = {left_of(index), -1, left_of(index) + Width, 1};
        const double facing = Interpolate(rectangle, x, y, [&](const Vector& view) {
            return Vector{std::abs(Dot(view, shaded))};
        })[0];
        const Vector reflection = Interpolate(rectangle, x, y, [&](const Vector& view) {
            const double cosine = Dot(view, shaded);
            return Vector{view[0] - 2 * cosine * shaded[0], view[1] - 2 * cosine * shaded[1],
                view[2] - 2 * cosine * shaded[2]};
        });
        const double plane = Distance - DepthScale * Near / (DepthScale + 1);
        const double fog = std::clamp(1 - (plane - FogNear) / (FogFar - FogNear), 0.0, 1.0);
        const double sun = -Dot(shaded, SunDirection);
        const Color below = PixelColor(dry, pixel_x, pixel_y);
        const bool reflective = surfaces[index].cube != 0 || shader == "def_shaders\\def_trans";
        const Color mirror =
            reflective ? cube_color(surfaces[index].cube, reflection) : Color{};
        Color result;
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const double texel = Base[channel];
            if (shader.ends_with("lightplanes") || shader.ends_with("weapons_old"))
            {
                result[channel] = below[channel] + texel * BaseAlpha * facing;
                continue;
            }
            if (shader == "models\\pautina")
            {
                const double fade = 1.3 * (1 - facing);
                const double source = std::min(texel * fade, 1.0);
                result[channel] = source * source + below[channel] *
                    (1 - std::min(BaseAlpha * fade * fog * fog, 1.0));
                continue;
            }
            if (shader == "models\\xanomaly")
            {
                const double fade = .9 * facing;
                result[channel] = std::lerp(
                    below[channel], texel * fade, BaseAlpha * fade * fog * fog);
                continue;
            }
            if (shader == "models\\xdistort")
            {
                const double glow = BaseAlpha * (1 - facing) * fog * fog;
                result[channel] = std::lerp(below[channel], glow, glow);
                continue;
            }
            const double sky = Hemi[channel] * (.5 + .5 * shaded[1]);
            const double lit = !level ? Ambient[channel] +
                    ObjectSky * std::max(shaded[1], 0.0) * Hemi[channel] +
                    ObjectSun * std::clamp(sun, 0.0, 1.0) * Sun[channel] :
                shader == "def_shaders\\def_trans_v" ? Ambient[channel] + Baked[channel] +
                    sky * VertexHemi / 255.0 + Sun[channel] * sun * 128 / 255.0 :
                Ambient[channel] + LightLightmap[channel] + Sun[channel] * sun * SunLightmap +
                    sky * HemiLightmap;
            const double color = reflective ?
                std::lerp(mirror[channel], texel, BaseAlpha) : texel;
            const bool foggy = shader != "models\\transparent";
            const double final_color = foggy ?
                std::lerp(Fog[channel], color * lit * 2, fog) : color * lit * 2;
            const double alpha = foggy ? BaseAlpha * fog * fog : BaseAlpha;
            result[channel] =
                std::lerp(below[channel], std::clamp(final_color, 0.0, 1.0), alpha);
        }
        return result;
    };
    const ScreenshotImage image = device.capture(front);
    std::list<Quad> reversed_quads;
    const ScreenshotImage reversed = device.capture(draw_surfaces(true, reversed_quads));
    for (std::size_t index = 0; index != surfaces.size(); ++index)
    {
        const auto x = static_cast<std::uint32_t>((left_of(index) + Width * .4 + 1) * 160);
        for (const std::uint32_t y : {70U, 110U})
        {
            RequirePixel(image, x, y, expected(index, x, y), surfaces[index].shader);
            RequirePixel(reversed, x, y, PixelColor(dry, x, y),
                std::string("the back of ") + surfaces[index].shader);
        }
    }

    // Behind the wall, only the HUD glass is visible.
    const std::uint32_t flags = r5_ordered_shader_flags("models\\transparent");
    const Quad behind = quad(-1, -1, 0, 1, 20, PulledNormal, flags);
    const Quad hud = quad(0, -1, 1, 1, 20, PulledNormal, flags | 1U);
    const ScreenshotImage depth =
        device.capture(std::array{wall, behind.draw(glass), hud.draw(glass)});
    RequirePixel(depth, 80, 90, PixelColor(dry, 80, 90), "world glass behind a wall");
    const Quad open = quad(0, -1, 1, 1, Distance, PulledNormal, flags);
    RequirePixel(depth, 240, 90, PixelColor(device.capture(std::array{wall, open.draw(glass)}),
        240, 90), "HUD glass must not test the depth of the world");

    // models_lfo_light_dot_weapons.ps covers 64 pixels here at a HUD FOV of 0.225.
    const Quad lens = quad(-1, -1, 1, 1, Distance, PulledNormal,
        r5_ordered_shader_flags("models\\lfo_light_dot_weapons"));
    const std::array sight_draws = {wall, lens.draw(dot)};
    RequirePixel(device.capture(sight_draws), 150, 80, PixelColor(dry, 150, 80),
        "a sight dot without aiming");
    sight = {.5f, .225f};
    const ScreenshotImage aimed = device.capture(sight_draws);
    const auto dot_color = [&](std::uint32_t x, std::uint32_t y, const Color& color, double alpha) {
        Color result;
        for (std::size_t channel = 0; channel != 3; ++channel)
            result[channel] = std::lerp(
                PixelColor(dry, x, y)[channel], color[channel] * .5, alpha * .5);
        return result;
    };
    RequirePixel(aimed, 150, 80, dot_color(150, 80, {1, .2, .1}, .8), "sight dot, upper half");
    RequirePixel(aimed, 190, 100, dot_color(190, 100, {.1, .9, .2}, .5), "sight dot, lower half");
    RequirePixel(aimed, 120, 80, PixelColor(dry, 120, 80), "beside the sight dot");
    RequirePixel(aimed, 160, 130, PixelColor(dry, 160, 130), "below the sight dot");
    Require(!device.core.fatal_failed(), "transparent surfaces were fatal");
}

// The production graph against a CPU copy of particle_distort.ps and of the
// distortion in combine_2_naa.ps. The mask moves the edges of the scene.
void DistortionMovesTheImageLikeR4()
{
    Device device;
    constexpr double FogFar = 14, Distance = 2;
    device.frame_setup = [](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.environment_ambient = {1, 1, 1, 1};
        frame.fog_parameters = {0, FogFar, 0, 0};
    };
    // The second one is for shaders that blend with src_color, which would
    // saturate the mask with the first.
    constexpr std::array<std::array<std::uint8_t, 4>, 2> Shapes = {
        {{230, 77, 0, 210}, {128, 50, 0, 210}}};
    const std::vector<std::uint32_t> materials = device.create_color_materials(
        {{230, 30, 30, 255}, {30, 30, 230, 255}, {30, 230, 30, 255}, Shapes[0], Shapes[1],
            {127, 127, 200, 210}});
    // Red and blue walls, a green post in front of the blue one, and sky below.
    const std::array<Quad, 3> scene = {quad(-1, -1, 0, .5, 10, 0xff80ff80, 0),
        quad(0, -1, 1, .5, 10, 0xff80ff80, 0), quad(.25, -1, .5, .5, 3, 0xff80ff80, 0)};
    std::vector<R5GameplayDrawInput> draws;
    for (std::size_t index = 0; index != scene.size(); ++index)
        draws.push_back(opaque(scene[index], materials[index]));
    const ScreenshotImage dry = device.capture(draws);

    constexpr double Neutral = 127 / 255.0;
    constexpr std::uint32_t PulledNormal = 0xff1890a0;
    const Vector normal = Normalize({0xa0 / 127.5 - 1, 0x90 / 127.5 - 1, 0x18 / 127.5 - 1});
    // Where combine_2_naa.ps finds the color of a pixel, before its depth test.
    const auto source_of = [&](const std::string& shader, std::uint32_t x, std::uint32_t y) {
        const double facing = Interpolate({-1, -1, 1, 1}, (x + .5) / 160 - 1, (y + .5) / 90 - 1,
            [&](const Vector& view) { return Vector{std::abs(Dot(view, normal))}; })[0];
        const double fog = 1 - (Distance - DepthScale * Near / (DepthScale + 1)) / FogFar;
        const double color = shader == "particles\\xdistort" ? (.4 + .8 + .6) * .33 :
            .99 * (shader == "models\\xanomaly" ? .9 * facing :
                shader == "models\\pautina" ? 1.3 * (1 - facing) :
                shader == "models\\xdistortinv" ? facing : 1 - facing);
        const bool source_color = shader.starts_with("models\\xdistort");
        const auto& texel = Shapes[source_color];
        const double alpha = std::min(texel[3] / 255.0 * color * fog * fog, 1.0);
        std::array<double, 2> position = {x + .5, y + .5};
        for (std::size_t axis = 0; axis != 2; ++axis)
        {
            const double shape = texel[axis] / 255.0;
            const double mask = std::min(Neutral * (1 - alpha) + shape *
                (source_color ? shape : alpha), 1.0);
            position[axis] += (mask - Neutral) * .05 * (axis ? 180 : 320);
        }
        return position;
    };
    constexpr std::uint32_t White = 0xff000000 | 102 << 16 | 204 << 8 | 153;
    for (const std::string shader : {"particles\\xdistort", "models\\xanomaly",
             "models\\pautina", "models\\xdistort", "models\\xdistortinv"})
    {
        const bool particle = shader.starts_with("particles");
        const Quad lens = quad(-1, -1, 1, 1, Distance, particle ? White : PulledNormal,
            r5_distortion_flags(*r5_distortion(shader),
                particle ? R5TransparentKind::Particle : R5TransparentKind::Faded));
        draws.push_back(lens.draw(materials[shader.starts_with("models\\xdistort") ? 4 : 3]));
        // Particles have no back.
        static constexpr std::array<std::uint32_t, 6> reversed = {2, 1, 0, 3, 1, 2};
        if (particle)
            draws.back().dynamic_indices = reversed;
        const ScreenshotImage image = device.capture(draws);
        draws.pop_back();
        int moved = 0;
        const auto check = [&](std::uint32_t x, std::uint32_t y, bool blocked) {
            const std::array<double, 2> source = source_of(shader, x, y);
            const auto color_at = [&](double error) {
                return blocked ? PixelColor(dry, x, y) :
                    PixelColor(dry, static_cast<std::uint32_t>(source[0] + error),
                        static_cast<std::uint32_t>(source[1] + error));
            };
            const Color expected = color_at(.05);
            // The mask has 8 bits, so its rounding can decide at an edge.
            if (expected != color_at(-.05))
                return;
            moved += expected != PixelColor(dry, x, y);
            RequirePixel(image, x, y, expected, shader);
        };
        // The red wall shows the blue one, but the blue wall not the post.
        for (std::uint32_t x = 145; x != 165; ++x)
            check(x, 60, false);
        Require(moved != 0, shader + " did not move an edge");
        for (std::uint32_t x = 192; x != 200; ++x)
            check(x, 60, source_of(shader, x, 60)[0] >= 200);
        // The sky takes the colors of the wall above it.
        for (std::uint32_t y = 135; y != 138; ++y)
            check(60, y, false);
    }

    // The blue channel mixes in the bloom, which is black here.
    const Quad blue = quad(-1, -1, 1, 1, Distance, White,
        r5_distortion_flags({}, R5TransparentKind::Particle));
    draws.push_back(blue.draw(materials[5]));
    const ScreenshotImage darker = device.capture(draws);
    draws.pop_back();
    const double fog = 1 - (Distance - DepthScale * Near / (DepthScale + 1)) / FogFar;
    const double share = std::round(200 * 210 / 255.0 * 1.8 * .33 * fog * fog) / 255;
    for (const std::uint32_t x : {60, 180, 220})
    {
        Color expected = PixelColor(dry, x, 60);
        for (double& channel : expected)
            channel *= 1 - share;
        RequirePixel(darker, x, 60, expected, "blue distortion");
    }

    const Quad behind = quad(-1, -1, 1, 1, 20, White,
        r5_distortion_flags({}, R5TransparentKind::Particle));
    draws.push_back(behind.draw(materials[3]));
    RequirePixel(device.capture(draws), 158, 60, PixelColor(dry, 158, 60),
        "a wall must hide the distortion behind it");
    Require(!device.core.fatal_failed(), "distortion was fatal");
}

// stub_default.ps and effects_sun.vs: lightning in the scene, its glow over the
// sky, and lens flares over everything.
void SkySpritesMatchR4()
{
    Device device;
    bool sun = false;
    device.frame_setup = [&sun](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.sun_disc = {0, 0, 2, 2};
        frame.sun_disc_color = {1, 1, 1, sun ? 1.f : 0.f};
        frame.environment_ambient = {.5f, .4f, .3f, 1};
        // Neither may touch these sprites.
        frame.fog_parameters = {0, 40, 0, 0};
        frame.renderer_settings0[1] = 1;
    };
    constexpr std::array<std::array<std::uint8_t, 4>, 1> color = {{{200, 160, 120, 150}}};
    device.images.sun_disc = device.create_color_textures(color).front();
    const std::uint32_t material = device.create_material(device.images.sun_disc).slot;
    const Quad wall_quad = quad(-1, -1, 0, 1, 10, 0xff80ff80, 0);
    const R5GameplayDrawInput wall = opaque(wall_quad, material);
    const auto flags = [](R5OrderedStream stream, R5TransparentKind kind) {
        return r5_ordered_draw_flags(stream, R5DrawBlend::AlphaAdd) |
            (static_cast<std::uint32_t>(kind) << R5GameplayDrawKindShift);
    };
    constexpr std::uint32_t Argb = 0xc0ff8040;
    using enum R5OrderedStream;
    // Three bands: lightning in front of the wall, a glow in front of it, and a
    // flare behind it.
    const std::array<Quad, 3> sprites = {
        quad(-1, -1, 1, -.4, 9.95, Argb, flags(Transparent, R5TransparentKind::Plain)),
        quad(-1, -.4, 1, .4, 5, Argb, flags(Transparent, R5TransparentKind::PlainSky)),
        quad(-1, .4, 1, 1, 50, Argb, flags(Flares, R5TransparentKind::Plain))};
    std::vector<R5GameplayDrawInput> draws = {wall};
    for (int frame = 0; frame != 8; ++frame)
        device.render(draws);
    const ScreenshotImage dry = device.capture(draws);
    sun = true;
    const ScreenshotImage sunny = device.capture(draws);
    sun = false;
    RequirePixel(sunny, 80, 90, PixelColor(dry, 80, 90), "the sun shines through a fogged wall");
    for (const Quad& sprite : sprites)
        draws.push_back(sprite.draw(material));
    // Sprites have no back.
    static constexpr std::array<std::uint32_t, 6> reversed = {2, 1, 0, 3, 1, 2};
    draws.back().dynamic_indices = reversed;
    const ScreenshotImage image = device.capture(draws);
    const Color added = {200 / 255.0 * 192 / 255 * 150 / 255, 160 / 255.0 * 128 / 255 * 192 / 255 *
        150 / 255, 120 / 255.0 * 64 / 255 * 192 / 255 * 150 / 255};
    for (const std::uint32_t x : {80U, 240U})
    {
        for (const std::uint32_t y : {20U, 90U, 160U})
        {
            Color expected = PixelColor(dry, x, y);
            if (y != 90 || x == 240)
            {
                for (std::size_t channel = 0; channel != 3; ++channel)
                    expected[channel] += added[channel];
            }
            RequirePixel(image, x, y, expected, "sky sprite");
        }
    }
    Require(!device.core.fatal_failed(), "sky sprites were fatal");
}

// hud3d.ps: the display of a detector in the hand, which the game draws as UI.
void DeviceDisplaysMatchR4()
{
    Device device;
    device.frame_setup = [](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.camera_hud_view_projection = frame.hud_view_projection;
        frame.inverse_camera_hud_view_projection = frame.inverse_hud_view_projection;
        // Objects fixed to the camera have a wider view than the hands.
        frame.camera_hud_view_projection[0] *= .5f;
        frame.environment_ambient = {1, 1, 1, 1};
        // The display ignores fog.
        frame.fog_parameters = {0, 4, 0, 0};
    };
    const std::vector<std::uint32_t> materials = device.create_color_materials(
        {{60, 80, 100, 255}, {40, 220, 90, 160}});
    constexpr std::uint32_t Hud = 1;
    const auto hud_quad = [](double left, double right, double z) {
        return quad(left, -1, right, 1, z, 0xff80ff80, 0);
    };
    // The device, and a wall that is closer than the device in world units.
    // Everything in the hand still covers the world.
    const Quad body_quad = hud_quad(-.5, .5, 2), wall_quad = hud_quad(-1, 1, 1);
    R5GameplayDrawInput body = opaque(body_quad, materials[0]);
    body.flags = Hud;
    body.family = R5GameplayShaderFamily::Hud;
    std::vector<R5GameplayDrawInput> draws = {opaque(wall_quad, materials[0]), body};
    const ScreenshotImage dry = device.capture(draws);
    const std::uint32_t flags = Hud |
        r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Alpha) |
        (static_cast<std::uint32_t>(R5TransparentKind::Plain) << R5GameplayDrawKindShift);
    // One in front of the device and one inside it.
    const std::array<Quad, 2> displays = {quad(-.4, -.8, .4, -.1, 1.99, 0xffffffff, flags),
        quad(-.4, .1, .4, .8, 2.01, 0xffffffff, flags)};
    for (const Quad& display : displays)
        draws.push_back(display.draw(materials[1]));
    const ScreenshotImage image = device.capture(draws);
    constexpr Color Texel = {40 / 255.0, 220 / 255.0, 90 / 255.0};
    RequirePixel(image, 160, 50, Blend(PixelColor(dry, 160, 50), Texel, 160 / 255.0),
        "the display of a device");
    RequirePixel(image, 160, 130, PixelColor(dry, 160, 130),
        "a display behind the device must stay hidden");
    // Fixed to the camera, a display is half as wide here.
    draws.resize(2);
    const Quad fixed = quad(-.4, -.8, .4, -.1, 1.99, 0xffffffff, flags + 1);
    draws.push_back(fixed.draw(materials[1]));
    const ScreenshotImage camera = device.capture(draws);
    RequirePixel(camera, 160, 50, Blend(PixelColor(dry, 160, 50), Texel, 160 / 255.0),
        "the display of an object fixed to the camera");
    RequirePixel(camera, 200, 50, PixelColor(dry, 200, 50),
        "an object fixed to the camera must not use the view of the hands");
    Require(!device.core.fatal_failed(), "a display was fatal");
}

// A screen lies less than a millimetre over its device, and the near plane of
// the hands is 5 mm away. Far from the origin of the level the depth must still
// tell them apart, from every side.
void HandsKeepTheirDepthFarFromTheOrigin()
{
    Device device;
    using Vector3 = std::array<double, 3>;
    constexpr Vector3 Camera = {-199.3, -18.7, -157.4};
    constexpr double NearPlane = .005, FarPlane = 300, Scale = 3, Distance = .4, Gap = .0003;
    Vector3 right = {1, 0, 0}, up = {0, 1, 0}, forward = {0, 0, 1};
    device.frame_setup = [&](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.camera_position = {static_cast<float>(Camera[0]), static_cast<float>(Camera[1]),
            static_cast<float>(Camera[2]), 1};
        // A lamp at the camera, so the device must look the same in all views.
        R5GpuLightRecord lamp;
        lamp.position_and_range = frame.camera_position;
        lamp.color_and_specular = {1, 1, 1, 0};
        device.scene.lights = {lamp};
        frame.renderer_settings0[0] = 1;
        // Rows of a matrix for row vectors, as the engine stores them.
        const auto look = [&](double near_plane, const Vector3& eye, auto& matrix, auto& inverse) {
            const double depth = FarPlane / (FarPlane - near_plane);
            std::array<double, 16> exact = {};
            exact[14] = -depth * near_plane;
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                const std::array<double, 4> row = {right[axis] * Scale * 9 / 16, up[axis] * Scale,
                    forward[axis] * depth, forward[axis]};
                for (std::size_t column = 0; column != 4; ++column)
                {
                    exact[axis * 4 + column] = row[column];
                    exact[12 + column] -= eye[axis] * row[column];
                }
            }
            float projection[16];
            std::ranges::transform(
                exact, projection, [](double value) { return static_cast<float>(value); });
            store_r5_gameplay_matrix(projection, matrix);
            Require(store_r5_gameplay_inverse_matrix(projection, inverse), "no inverse matrix");
        };
        look(NearPlane, {}, frame.hud_view_projection, frame.inverse_hud_view_projection);
        look(.2, Camera, frame.view_projection, frame.inverse_view_projection);
    };
    const std::vector<std::uint32_t> materials = device.create_color_materials(
        {{60, 80, 100, 255}, {40, 220, 90, 255}});
    constexpr std::uint32_t Hud = 1;
    int hidden = 0;
    Color lit = {};
    for (int view = 0; view != 24; ++view)
    {
        const double yaw = .37 + .81 * view, pitch = 1.1 * std::sin(2.3 * view);
        forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch),
            std::cos(yaw) * std::cos(pitch)};
        right = {std::cos(yaw), 0, -std::sin(yaw)};
        up = {-std::sin(yaw) * std::sin(pitch), std::cos(pitch),
            -std::cos(yaw) * std::sin(pitch)};
        // The device moves as a model, but its screen arrives in world space.
        const Quad body({-.06f, -.04f, .07f, .05f}, 0.f, PackedTowardCamera, 0);
        R5GameplayDrawInput model = opaque(body, materials[0]);
        model.flags = Hud;
        model.family = R5GameplayShaderFamily::Hud;
        Quad screen({-.04f, -.02f, .04f, .02f}, 0.f, 0xffffffff, Hud |
            r5_ordered_draw_flags(R5OrderedStream::Transparent, R5DrawBlend::Alpha) |
            static_cast<std::uint32_t>(R5TransparentKind::Plain) << R5GameplayDrawKindShift);
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            const double middle = Camera[axis] + forward[axis] * Distance;
            model.world[axis] = static_cast<float>(right[axis]);
            model.world[4 + axis] = static_cast<float>(up[axis]);
            model.world[8 + axis] = static_cast<float>(forward[axis]);
            model.world[12 + axis] = static_cast<float>(middle);
            model.bounding_sphere[axis] = static_cast<float>(middle);
        }
        model.bounding_sphere[3] = .1f;
        const auto corners = screen.vertices;
        for (std::size_t corner = 0; corner != corners.size(); ++corner)
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                screen.vertices[corner].position[axis] = static_cast<float>(Camera[axis] +
                    forward[axis] * (Distance - Gap) +
                    right[axis] * corners[corner].position[0] +
                    up[axis] * corners[corner].position[1]);
            }
        }
        const std::array draws = {model, screen.draw(materials[1])};
        const ScreenshotImage image = device.capture(draws);
        for (const auto& [x, y] : {std::pair{160U, 90U}, {140U, 84U}, {180U, 96U}})
        {
            const Color color = PixelColor(image, x, y);
            hidden += std::abs(color[1] - 220 / 255.0) > .01 ||
                std::abs(color[0] - 40 / 255.0) > .01;
        }
        const Color body_color = PixelColor(image, 197, 90);
        if (view == 0)
            lit = body_color;
        Require(body_color[2] > .05 && std::abs(body_color[2] - lit[2]) < .02,
            "the lamp does not light the device in view " + std::to_string(view));
    }
    Require(hidden == 0, "a screen 0.3 mm over its device is hidden at " +
        std::to_string(hidden) + " of 72 places");
    Require(!device.core.fatal_failed(), "the hands were fatal");
}

// The other sources of the baked hemisphere, and terrain color.
void LightmapAndTerrainMatchR4()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    device.set_environment(scene);
    const r4::Color base = {.5f, .4f, .3f};

    // deffer_base_lmh_flat.ps: the lightmap alpha replaces the vertex value. The
    // sampler clamps, so the last row does not reach the coordinate 0.
    scene.hemi = .4f;
    scene.albedo = base;
    device.add_draw(device.core.create_sampled_opaque_material(device.create_solid(base),
            device.create_texture({{.9f, .1f, .9f, scene.hemi}, {.9f, .1f, .9f, 1.f}})),
        scene.depth, ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque);
    device.expect("lightmap hemisphere", pixel,
        r4::surface(scene, pixel.position(scene.depth)));

    // deffer_model_flat.vs: the sky that CROS_impl finds through three faces of a
    // cube replaces the vertex value. Here they are +x, +y, and -z.
    constexpr std::array<int, 3> packed = {0xa0, 0xe8, 0x50};
    scene.normal = r4::normalize(
        {packed[0] / 127.5f - 1.f, packed[1] / 127.5f - 1.f, packed[2] / 127.5f - 1.f});
    scene.hemi = .5f * scene.normal[0] + .3f * scene.normal[1] - .8f * scene.normal[2];
    device.draws.clear();
    device.add_draw(device.core.create_sampled_opaque_material(device.create_solid(base)),
        scene.depth, 0xff000000u | packed[2] << 16 | packed[1] << 8 | packed[0],
        R5GameplayShaderFamily::SkinnedOpaque, R5GameplayDrawObjectLight);
    device.draws.back().vegetation_color_scale = {.5f, .3f, 0.f, 1.f};
    device.draws.back().vegetation_color_bias = {0.f, 0.f, .8f, 1.f};
    device.expect("light of an object", pixel, r4::surface(scene, pixel.position(scene.depth)));
    scene.normal = r4::Up;

    // deffer_impl_flat.ps: twice the base times the details, weighted by the
    // normalized mask. The base alpha holds the hemisphere.
    scene.hemi = .7f;
    // The first channel of the detail normals, weighted by the same mask. The
    // others hold the normal.
    scene.gloss = 0.f;
    const std::array<r4::Color, 4> normals = {
        {{.6f, .4f, .9f}, {.3f, .5f, 1.f}, {.5f, .7f, .8f}, {.9f, .5f, .7f}}};
    r4::Color normal = {};
    const std::array<float, 4> gloss = {.2f, .6f, .4f, .8f};
    const std::array<r4::Color, 4> details = {
        {{.8f, .2f, .4f}, {.4f, .6f, .2f}, {.2f, .4f, .8f}, {.6f, .6f, .6f}}};
    const std::array<float, 4> mask = {.4f, .2f, .1f, .3f};
    R4MaterialTextures textures;
    textures.handles[0] = device.create_texture({{mask[0], mask[1], mask[2], mask[3]}});
    scene.albedo = {};
    for (std::size_t layer = 0; layer != details.size(); ++layer)
    {
        textures.handles[1 + layer] = device.create_solid(details[layer]);
        textures.handles[5 + layer] = device.create_solid(
            {gloss[layer], normals[layer][2], normals[layer][1]}, false, normals[layer][0]);
        for (std::size_t axis = 0; axis != 3; ++axis)
            normal[axis] += (r4::unorm(normals[layer][axis]) - .5f) * mask[layer] *
                (axis == 2 ? .5f : 1.f);
        scene.gloss += gloss[layer] * mask[layer];
        for (std::size_t channel = 0; channel != 3; ++channel)
            scene.albedo[channel] += 2.f * base[channel] * details[layer][channel] * mask[layer];
    }
    scene.normal = r4::bumped(r4::Axes, normal);
    // terrain_*_lm.dds: its alpha is the baked sun shadow, not a hemisphere.
    const TextureHandle baked_shadow = device.create_solid({}, false, 0.f);
    const SampledOpaqueMaterialHandle terrain = device.core.create_sampled_opaque_material(
        device.create_solid(base, false, scene.hemi), baked_shadow, R4MaterialRecipe::Terrain,
        textures);
    device.draws.clear();
    device.add_draw(terrain, scene.depth, ColorDevice::normal_hemi(1.f),
        R5GameplayShaderFamily::Terrain, R5GameplayDrawNear);
    device.expect("terrain", pixel, r4::surface(scene, pixel.position(scene.depth)));

    // Far away R4 compiles the same shader without the details.
    scene.albedo = base;
    scene.normal = r4::Up;
    scene.gloss = .001f;
    device.draws.clear();
    device.add_draw(terrain, scene.depth, ColorDevice::normal_hemi(1.f),
        R5GameplayShaderFamily::Terrain);
    device.expect("far terrain", pixel, r4::surface(scene, pixel.position(scene.depth)));
}

// R4 uber_deffer picks a shader from the textures of a surface and its distance.
// All of them read their textures in sload.h.
void BumpAndDetailTexturesMatchR4()
{
    ColorDevice device;
    const Pixel pixel{160, 58};
    r4::Scene scene = DaylightScene();
    // Low enough for a highlight on the tilted normals below.
    scene.sun_direction = {.1f, -.5f, -.85f};
    scene.sun_color = {.7f, .6f, .5f};
    device.set_environment(scene);
    const r4::Color base = {.3f, .25f, .2f};
    const TextureHandle base_texture = device.create_solid(base);
    const r4::Color position = pixel.position(scene.depth);

    // Gloss, then the normal in reverse order.
    const std::array<float, 4> bump = {.7f, .95f, .55f, .45f};
    const r4::Color error = {.6f, .45f, .5f};
    const std::array<float, 4> detail_bump = {.8f, .7f, .4f, .6f};
    const r4::Color detail_error = {.45f, .8f, .55f};
    const std::array<float, 4> detail = {.8f, .4f, .6f, .7f};
    const auto texture = [&device](const std::array<float, 4>& color)
    { return device.create_texture({color}); };

    // Four rows, of which the scaled coordinate meets the second.
    device.uv = {0.f, .3f};
    R4MaterialTextures all;
    all.detail_scale = 1.25f;
    const auto slot = [](R4MaterialTextures& textures, R4SurfaceTexture kind) -> TextureHandle&
    { return textures.handles[static_cast<std::size_t>(kind)]; };
    slot(all, R4SurfaceTexture::Bump) = texture(bump);
    slot(all, R4SurfaceTexture::BumpError) = device.create_solid(error);
    slot(all, R4SurfaceTexture::Detail) =
        device.create_texture({{1, 1, 1, 1}, detail, {0, 0, 0, 0}, {1, 0, 1, 0}});
    slot(all, R4SurfaceTexture::DetailBump) = texture(detail_bump);
    slot(all, R4SurfaceTexture::DetailBumpError) = device.create_solid(detail_error);

    const auto add = [](r4::Color left, const r4::Color& right) {
        for (std::size_t axis = 0; axis != 3; ++axis)
            left[axis] += right[axis];
        return left;
    };
    const auto check = [&](const std::string& name, const R4MaterialTextures& textures,
                           std::uint32_t flags = R5GameplayDrawNear) {
        device.draws.clear();
        device.add_draw(device.core.create_sampled_opaque_material(
                base_texture, {}, R4MaterialRecipe::Opaque, textures),
            scene.depth, ColorDevice::normal_hemi(scene.hemi),
            R5GameplayShaderFamily::RigidOpaque, flags);
        device.expect(name, pixel, r4::surface(scene, position));
    };
    const auto without = [&](std::initializer_list<R4SurfaceTexture> kinds) {
        R4MaterialTextures textures = all;
        for (const R4SurfaceTexture kind : kinds)
            slot(textures, kind) = {};
        return textures;
    };

    // Details need a near surface.
    scene.albedo = base;
    scene.normal = r4::bumped(r4::Axes, r4::bump_normal(bump, error));
    scene.gloss = bump[0] * bump[0];
    check("far bump", all, 0);
    check("bump without details", without({R4SurfaceTexture::Detail,
        R4SurfaceTexture::DetailBump, R4SurfaceTexture::DetailBumpError}));

    for (std::size_t channel = 0; channel != 3; ++channel)
        scene.albedo[channel] = base[channel] * detail[channel] * 2.f;
    scene.gloss = bump[0] * bump[0] * detail[3] * 2.f;
    check("bump and detail color",
        without({R4SurfaceTexture::DetailBump, R4SurfaceTexture::DetailBumpError}));

    scene.gloss = bump[0] * bump[0] * detail_bump[0] * 2.f;
    scene.normal = r4::bumped(r4::Axes,
        add(r4::bump_normal(bump, error), r4::bump_normal(detail_bump, detail_error)));
    check("bump and detail bump", all);
    const r4::Color all_normal = scene.normal;

    // deffer_base_lmh_bump_db-hq.ps: the hemisphere comes from the lightmap.
    const float vertex_hemi = std::exchange(scene.hemi, .25f);
    device.draws.clear();
    device.add_draw(device.core.create_sampled_opaque_material(base_texture,
            device.create_solid({.9f, .1f, .9f}, false, scene.hemi), R4MaterialRecipe::Opaque, all),
        scene.depth, ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque,
        R5GameplayDrawNear);
    device.expect("lightmapped bump", pixel, r4::surface(scene, position));
    scene.hemi = vertex_hemi;

    // Details can double the gloss, which the 8-bit G-buffer of R4 cuts at 1.
    R4MaterialTextures glossy = all;
    slot(glossy, R4SurfaceTexture::Bump) = texture({.95f, bump[1], bump[2], bump[3]});
    scene.gloss = 1.f;
    check("clamped gloss", glossy);
    scene.gloss = bump[0] * bump[0] * detail_bump[0] * 2.f;

    // Mods may leave out an error texture.
    scene.normal = r4::bumped(r4::Axes,
        add(r4::bump_normal(bump), r4::bump_normal(detail_bump)));
    check("bump without errors",
        without({R4SurfaceTexture::BumpError, R4SurfaceTexture::DetailBumpError}));

    // deffer_base_flat_d.ps takes only the color.
    scene.normal = r4::Up;
    scene.gloss = 2.f / 255.f;
    check("flat and detail color", without({R4SurfaceTexture::Bump, R4SurfaceTexture::BumpError,
        R4SurfaceTexture::DetailBump, R4SurfaceTexture::DetailBumpError}));

    // A bump map that has not arrived leaves the surface flat, and then appears.
    R4MaterialTextures late;
    slot(late, R4SurfaceTexture::Bump) = device.core.reserve_sampled_image(
        {.format = TextureFormat::Rgba8Unorm, .width = 1, .height = 1, .mip_levels = 1,
            .array_layers = 1});
    scene.albedo = base;
    check("bump still loading", late);
    R5PreparedSampledImage image;
    image.width = image.height = image.mip_levels = image.array_layers = 1;
    image.subresources.push_back({.width = 1, .height = 1, .data_size = 4});
    for (const float channel : bump)
        image.data.push_back(Unorm(channel));
    Require(device.core.enqueue_sampled_image(
                slot(late, R4SurfaceTexture::Bump), std::move(image)),
        "texture upload was not queued");
    scene.normal = r4::bumped(r4::Axes, r4::bump_normal(bump));
    scene.gloss = bump[0] * bump[0];
    device.expect("bump has loaded", pixel, r4::surface(scene, position));

    // Trees that bend take their axes from the position, and static ones from the
    // vertices.
    const auto check_tree = [&](const std::string& name, std::uint32_t flags) {
        device.draws.clear();
        device.add_draw(device.core.create_sampled_opaque_material(
                base_texture, {}, R4MaterialRecipe::TreeWind, all),
            scene.depth, ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::Tree,
            flags | R5GameplayDrawNear);
        device.draws.back().vegetation_color_bias[3] = scene.hemi;
        device.expect(name, pixel, r4::surface(scene, position));
    };
    for (std::size_t channel = 0; channel != 3; ++channel)
        scene.albedo[channel] = base[channel] * detail[channel] * 2.f;
    scene.gloss = bump[0] * bump[0] * detail_bump[0] * 2.f;
    scene.normal = all_normal;
    check_tree("static tree", R5GameplayDrawTreeStatic);

    // deffer_tree_bump.vs, blended over the triangle of add_draw.
    const auto cross = [](const r4::Color& left, const r4::Color& right) -> r4::Color {
        return {left[1] * right[2] - left[2] * right[1], left[2] * right[0] - left[0] * right[2],
            left[0] * right[1] - left[1] * right[0]};
    };
    const std::array<float, 3> weights = {
        1.f - (position[0] + 1.f) / 4.f - (position[1] + 1.f) / 4.f,
        (position[0] + 1.f) / 4.f, (position[1] + 1.f) / 4.f};
    const std::array<r4::Color, 3> corners = {
        {{-1.f, -1.f, scene.depth}, {3.f, -1.f, scene.depth}, {-1.f, 3.f, scene.depth}}};
    std::array<r4::Color, 3> axes = {};
    for (std::size_t corner = 0; corner != corners.size(); ++corner)
    {
        const r4::Color normal = r4::normalize(corners[corner]);
        const r4::Color tangent = r4::normalize(cross(normal, {0.f, 0.f, 1.f}));
        const std::array<r4::Color, 3> vertex = {
            tangent, r4::normalize(cross(normal, tangent)), normal};
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            for (std::size_t channel = 0; channel != 3; ++channel)
                axes[axis][channel] += vertex[axis][channel] * weights[corner];
        }
    }
    scene.normal = r4::bumped(axes,
        add(r4::bump_normal(bump, error), r4::bump_normal(detail_bump, detail_error)));
    check_tree("wind tree", 0);
}

constexpr r4::Color TowardCamera = {0.f, 0.f, -1.f};

// sload.h UpdateTC with steep parallax. The heights are rows of a texture, so
// only v counts for them.
std::array<float, 2> SteepParallax(const std::array<float, 2>& tcdh, const r4::Color& eye,
    float depth, const std::function<float(float)>& height)
{
    if (depth >= 12.f)
        return tcdh;
    const float nNumSteps = std::lerp(25.f, 5.f, eye[2]);
    const float fStepSize = 1.f / nNumSteps;
    const std::array<float, 2> vDelta = {eye[0] * -.013f * 1.2f, eye[1] * -.013f * 1.2f};
    float v = tcdh[1], fCurrHeight = 0.f, fCurrentBound = 1.f;
    for (int i = 0; static_cast<float>(i) < nNumSteps; ++i)
    {
        if (fCurrHeight < fCurrentBound)
        {
            v += fStepSize * vDelta[1];
            fCurrHeight = height(v);
            fCurrentBound -= fStepSize;
        }
    }
    v -= fStepSize * vDelta[1];
    const float fDelta2 = fCurrentBound + fStepSize - height(v);
    const float fDelta1 = fCurrentBound - fCurrHeight;
    const float fParallaxAmount = (fCurrentBound * fDelta2 -
        (fCurrentBound + fStepSize) * fDelta1) / (fDelta2 - fDelta1);
    const float t = std::clamp((depth - 12.f) / (8.f - 12.f), 0.f, 1.f);
    const float fParallaxFade = t * t * (3.f - 2.f * t);
    return {tcdh[0] + vDelta[0] * ((1.f - fParallaxAmount) * fParallaxFade),
        tcdh[1] + vDelta[1] * ((1.f - fParallaxAmount) * fParallaxFade)};
}

void SteepParallaxMatchesR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    using Rows = std::vector<std::array<float, 4>>;
    // The error of the normal is constant; its alpha is the height.
    const r4::Color error = {.6f, .45f, .5f};
    Rows heights, colors, details;
    for (const float height : {.9f, .2f, .6f, .1f, 1.f, .4f, .7f, 0.f})
        heights.push_back({error[0], error[1], error[2], height});
    // Fine enough that a shift by the relief, at most 1.6% of the texture, shows.
    for (int row = 0; row != 128; ++row)
    {
        const float step = static_cast<float>(row % 4) / 4.f;
        colors.push_back({.1f + step, .8f - step, row % 8 < 4 ? .2f : .6f, 1.f});
        details.push_back({.5f, row % 16 < 8 ? .3f : .7f, .5f, .5f});
    }
    const auto sample = [](const Rows& rows, float v, std::size_t channel) {
        const auto size = static_cast<int>(rows.size());
        const float at = v * static_cast<float>(size) - .5f, first = std::floor(at);
        const auto row = [&](int index) {
            return r4::unorm(rows[static_cast<std::size_t>((index % size + size) % size)][channel]);
        };
        return std::lerp(row(static_cast<int>(first)), row(static_cast<int>(first) + 1), at - first);
    };
    const std::array<float, 4> bump = {.3f, .5f, .9f, .5f};
    R4MaterialTextures textures;
    const auto slot = [&textures](R4SurfaceTexture kind) -> TextureHandle&
    { return textures.handles[static_cast<std::size_t>(kind)]; };
    slot(R4SurfaceTexture::Bump) = device.create_texture({bump});
    slot(R4SurfaceTexture::BumpError) = device.create_texture(heights);
    slot(R4SurfaceTexture::Detail) = device.create_texture(details);
    textures.detail_scale = 1.5f;
    const TextureHandle base = device.create_texture(colors);

    bool shifted = false;
    const auto check = [&](const std::string& name, bool steep, std::uint32_t flags,
                           float depth, bool moves) {
        device.set_environment(scene);
        // The same picture, seen from another distance.
        for (float& element : device.frame.view_projection)
            element *= depth;
        textures.steep_parallax = steep;
        device.draws.clear();
        device.add_draw(device.core.create_sampled_opaque_material(
                base, {}, R4MaterialRecipe::Opaque, textures),
            scene.depth, ColorDevice::normal_hemi(scene.hemi),
            R5GameplayShaderFamily::RigidOpaque, flags);
        auto& corners = device.triangles.back();
        for (auto& corner : corners)
            corner.uv0 = {corner.position[1] * .2f, corner.position[0] * .3f + .4f};
        // The surface faces up, and world y grows downward on the screen.
        for (const Pixel pixel : {Pixel{40, 20}, Pixel{100, 30}, Pixel{161, 10}, Pixel{230, 50},
                 Pixel{300, 70}})
        {
            const r4::Color position = pixel.position(scene.depth);
            const r4::Color view = r4::normalize({-position[0], -position[1], -position[2]});
            const r4::Color eye = r4::normalize({r4::dot(r4::Axes[0], view),
                r4::dot(r4::Axes[1], view), r4::dot(r4::Axes[2], view)});
            const std::array<float, 2> plain = {position[1] * .2f, position[0] * .3f + .4f};
            const auto uv = moves ? SteepParallax(plain, eye, depth,
                [&](float v) { return sample(heights, v, 3); }) : plain;
            r4::Scene expected = scene;
            expected.normal = r4::bumped(r4::Axes, r4::bump_normal(bump, error));
            expected.gloss = r4::unorm(bump[0]) * r4::unorm(bump[0]);
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                expected.albedo[channel] = sample(colors, uv[1], channel);
                if (flags & R5GameplayDrawNear)
                    expected.albedo[channel] *= 2.f * sample(details, uv[1] * 1.5f, channel);
            }
            if (flags & R5GameplayDrawNear)
                expected.gloss *= 2.f * r4::unorm(.5f);
            shifted = shifted || std::abs(sample(colors, uv[1], 0) -
                sample(colors, plain[1], 0)) > .1f;
            device.expect(name + " at " + std::to_string(pixel.x), pixel,
                r4::surface(expected, position));
        }
    };
    check("steep parallax", true, R5GameplayDrawNear, 1.f, true);
    Require(shifted, "the relief changes too little to be tested");
    check("steep parallax fades", true, R5GameplayDrawNear, 10.f, true);
    check("steep parallax has ended", true, R5GameplayDrawNear, 12.5f, false);
    check("far surface", true, 0, 1.f, false);
    check("parallax is off", false, R5GameplayDrawNear, 1.f, false);
}

// The bump texels of the four terrain layers, as x, y and z.
using TerrainBumps = std::array<r4::Color, 4>;
constexpr std::array<float, 4> TerrainMask = {.4f, .2f, .1f, .3f};

// Adds terrain that faces the camera, with v pointing up. Its details are neutral.
void AddBumpedTerrain(ColorDevice& device, const r4::Scene& scene,
    const TerrainBumps& bumps, float u_per_metre, float v_per_metre)
{
    R4MaterialTextures textures;
    textures.detail_scale = 144.f;
    textures.handles[0] = device.create_texture(
        {{TerrainMask[0], TerrainMask[1], TerrainMask[2], TerrainMask[3]}});
    for (std::size_t layer = 0; layer != bumps.size(); ++layer)
    {
        const r4::Color& bump = bumps[layer];
        textures.handles[1 + layer] = device.create_solid({.5f, .5f, .5f});
        textures.handles[5 + layer] =
            device.create_solid({scene.gloss, bump[2], bump[1]}, false, bump[0]);
    }
    device.add_draw(device.core.create_sampled_opaque_material(
            device.create_solid(scene.albedo, false, scene.hemi), {},
            R4MaterialRecipe::Terrain, textures),
        scene.depth, PackedTowardCamera, R5GameplayShaderFamily::Terrain, R5GameplayDrawNear);
    for (R5CanonicalVertex& vertex : device.triangles.back())
    {
        vertex.uv0 = {.3f + vertex.position[0] * u_per_metre,
            .4f + vertex.position[1] * v_per_metre};
        // The level compiler points them along u and v.
        vertex.tangent_lod_factor = u_per_metre < 0.f ? 0x00808000u : 0x008080ffu;
        vertex.binormal_lod_opacity = 0xff80ff80u;
    }
}

// deffer_impl_flat.ps: the blended bump, twice as strong, in the axes of the vertices.
r4::Color TerrainNormal(const TerrainBumps& bumps, bool mirrored)
{
    r4::Color mix = {};
    for (std::size_t layer = 0; layer != bumps.size(); ++layer)
    {
        for (std::size_t axis = 0; axis != 3; ++axis)
            mix[axis] += (r4::unorm(bumps[layer][axis]) - .5f) * TerrainMask[layer];
    }
    mix[2] *= .5f;
    constexpr float tilt = 1.f / 255.f;
    return r4::bumped({r4::normalize({mirrored ? -1.f : 1.f, tilt, tilt}),
        r4::normalize({tilt, 1.f, tilt}), r4::normalize({tilt, tilt, -1.f})}, mix);
}

void TerrainBumpMatchesR4AtEveryDistance()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {.6f, 0.f, .8f};
    scene.gloss = .4f;
    const TerrainBumps bumps = {
        {{.2f, .4f, 1.f}, {.4f, .8f, .8f}, {.6f, .2f, .6f}, {0.f, .6f, 1.f}}};
    // One pixel is 1/160 m. Cordon maps 1624 m to one unit of UV; a pixel
    // covers 3 mm of ground at the feet of the actor and 1 m far away.
    const auto check = [&](const std::string& name, float metres_per_pixel, bool mirrored) {
        const float uv_per_metre = metres_per_pixel * 160.f / 1624.f;
        scene.normal = TerrainNormal(bumps, mirrored);
        device.set_environment(scene);
        device.draws.clear();
        AddBumpedTerrain(device, scene, bumps,
            mirrored ? -uv_per_metre : uv_per_metre, uv_per_metre);
        device.expect(name, pixel, r4::surface(scene, pixel.position(scene.depth)));
    };
    check("terrain bump far away", 1.f, false);
    check("terrain bump at the feet", .003f, false);
    check("mirrored terrain bump at the feet", .003f, true);
}

// Textures with smooth gradients, lit by a lamp at night, by a storm, and by the sun. Each
// kind of material draws the same picture with 16-bit and with 32-bit floats.
void HalfFloatsKeepTheImage()
{
    ColorDevice device;
    if (!device.core.shader_float16())
    {
        Log.write("the device has no 16-bit floats");
        return;
    }
    std::uint32_t state = 11;
    const auto random = [&] {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / float{1 << 24};
    };
    constexpr std::uint32_t Size = 32;
    const auto noise = [&](const std::array<float, 4>& low, const std::array<float, 4>& high) {
        const TextureHandle texture = device.core.reserve_sampled_image(
            {.format = TextureFormat::Rgba8Unorm, .width = Size, .height = Size,
                .mip_levels = 1, .array_layers = 1});
        R5PreparedSampledImage image;
        image.width = image.height = Size;
        image.mip_levels = image.array_layers = 1;
        for (std::uint32_t texel = 0; texel != Size * Size; ++texel)
        {
            for (std::size_t channel = 0; channel != 4; ++channel)
                image.data.push_back(Unorm(std::lerp(low[channel], high[channel], random())));
        }
        image.subresources.push_back(
            {.width = Size, .height = Size, .data_size = image.data.size()});
        Require(device.core.enqueue_sampled_image(texture, std::move(image)),
            "texture upload was not queued");
        return texture;
    };
    const auto bump = [&] { return noise({.1f, .7f, .2f, .2f}, {.9f, 1.f, .8f, .8f}); };
    const auto error = [&] { return noise({.4f, .4f, .4f, 0.f}, {.6f, .6f, .6f, 1.f}); };
    const auto color = [&] { return noise({.02f, .02f, .02f, .8f}, {.7f, .6f, .5f, 1.f}); };
    const auto detail = [&] { return noise({.2f, .2f, .2f, .2f}, {.8f, .8f, .8f, .8f}); };

    struct Surface
    {
        const char* name;
        SampledOpaqueMaterialHandle material;
        R5GameplayShaderFamily family;
    };
    std::vector<Surface> surfaces;
    const auto add = [&](const char* name, R4MaterialRecipe recipe,
                         R5GameplayShaderFamily family, const R4MaterialTextures& textures) {
        surfaces.push_back({name, device.core.create_sampled_opaque_material(
            color(), {}, recipe, textures), family});
    };
    const auto slot = [](R4MaterialTextures& textures, R4SurfaceTexture kind) -> TextureHandle&
    { return textures.handles[static_cast<std::size_t>(kind)]; };
    R4MaterialTextures bumped;
    bumped.detail_scale = 3.f;
    add("flat", R4MaterialRecipe::Opaque, R5GameplayShaderFamily::RigidOpaque, bumped);
    slot(bumped, R4SurfaceTexture::Bump) = bump();
    slot(bumped, R4SurfaceTexture::BumpError) = error();
    add("bump", R4MaterialRecipe::Opaque, R5GameplayShaderFamily::RigidOpaque, bumped);
    slot(bumped, R4SurfaceTexture::Detail) = detail();
    slot(bumped, R4SurfaceTexture::DetailBump) = bump();
    slot(bumped, R4SurfaceTexture::DetailBumpError) = error();
    add("details", R4MaterialRecipe::Opaque, R5GameplayShaderFamily::RigidOpaque, bumped);
    bumped.steep_parallax = true;
    add("relief", R4MaterialRecipe::Opaque, R5GameplayShaderFamily::RigidOpaque, bumped);
    R4MaterialTextures layers;
    layers.detail_scale = 5.f;
    layers.handles[0] = noise({}, {1.f, 1.f, 1.f, 1.f});
    for (std::size_t layer = 0; layer != 4; ++layer)
    {
        layers.handles[1 + layer] = detail();
        layers.handles[5 + layer] = bump();
    }
    add("terrain", R4MaterialRecipe::Terrain, R5GameplayShaderFamily::Terrain, layers);

    r4::Scene storm = DaylightScene();
    storm.sun_color = {};
    storm.ambient = {.03f, .03f, .035f};
    storm.hemi_color = {.14f, .15f, .17f};
    r4::Scene night = storm;
    night.ambient = {.002f, .002f, .003f};
    night.hemi_color = {.008f, .008f, .01f};
    night.lights = {{{.3f, -.6f, .1f}, 3.f, {.5f, .4f, .25f}}};
    const std::array<std::pair<const char*, r4::Scene>, 3> scenes = {
        {{"night", night}, {"storm", storm}, {"day", DaylightScene()}}};

    std::array<std::vector<Image>, 2> images;
    for (const bool half_floats : {false, true})
    {
        device.publish_graph(half_floats ? Shaders::Shipped : Shaders::WithoutHalfFloats);
        for (const auto& [light, scene] : scenes)
        {
            device.set_environment(scene);
            for (const Surface& surface : surfaces)
            {
                device.draws.clear();
                device.triangles.clear();
                device.add_draw(surface.material, scene.depth, ColorDevice::normal_hemi(.4f),
                    surface.family, R5GameplayDrawNear);
                for (R5CanonicalVertex& vertex : device.triangles.back())
                    vertex.uv0 = {vertex.position[0] * .31f, vertex.position[1] * .17f};
                // The textures arrive during the first frames.
                for (int frame = 0; frame != 10; ++frame)
                    device.render_colors();
                images[half_floats].push_back(device.render_colors());
            }
        }
    }
    std::size_t index = 0;
    for (const auto& [light, scene] : scenes)
    {
        for (const Surface& surface : surfaces)
        {
            const Image& full = images[0][index];
            const Image& half = images[1][index++];
            std::array<std::size_t, 4> steps = {};
            float brightest = 0.f;
            for (std::size_t pixel = 0; pixel != full.pixels.size(); ++pixel)
            {
                float step = 0.f;
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    step = std::max(step, std::abs(
                        full.pixels[pixel][channel] - half.pixels[pixel][channel]) * 255.f);
                    brightest = std::max(brightest, full.pixels[pixel][channel]);
                }
                ++steps[std::min<std::size_t>(std::lround(step), 3)];
            }
            const std::string name = std::string(surface.name) + " at " + light;
            Log.write(name + ": brightest " + std::to_string(std::lround(brightest * 255.f)) +
                ", differ by 1: " + std::to_string(steps[1]) + ", 2: " +
                std::to_string(steps[2]) + ", more: " + std::to_string(steps[3]) + " pixels");
            // Bands show where it is dark. In bright light, two steps stay invisible.
            Require(brightest * 255.f > 20.f, name + " is too dark to be tested");
            const bool dark = &scene != &scenes.back().second;
            Require(steps[3] == 0 && (!dark || steps[2] == 0),
                name + ": the image with 16-bit floats differs");
            Require(steps[1] < full.pixels.size() / (dark ? 20 : 4),
                name + ": too many pixels change with 16-bit floats");
        }
    }
}

R5SunCascadeInput SunView(const r4::Scene& scene)
{
    R5SunCascadeInput input;
    input.camera_position = {0.f, 0.f, 0.f};
    input.camera_forward = {0.f, 0.f, 1.f};
    input.camera_right = {1.f, 0.f, 0.f};
    input.camera_up = {0.f, 1.f, 0.f};
    input.sun_direction = scene.sun_direction;
    input.tangent_half_vertical_fov = .66f;
    input.aspect_ratio = 16.f / 9.f;
    input.near_distance = .1f;
    return input;
}

R5GpuSunShadowData SunShadow(const r4::Scene& scene, float tangent_half_vertical_fov = .66f,
    const R5SunQualitySettings& quality = r5_sun_quality(R5SunQuality::Medium, 2048))
{
    R5SunCascadeInput view = SunView(scene);
    view.tangent_half_vertical_fov = tangent_half_vertical_fov;
    R5SunCascadeSettings settings = default_r5_sun_cascade_settings();
    settings.resolutions = quality.resolutions;
    R5SunCascadeSet cascades;
    Require(build_r5_sun_cascades(view, settings, cascades),
        "sun cascades were not built");
    R5GpuSunShadowData shadow;
    shadow.settings[0] = cascades.valid_mask;
    shadow.settings[2] = quality.filter;
    shadow.settings[3] = 2048;
    for (std::size_t index = 0; index != R5SunCascadeCount; ++index)
    {
        const R5SunCascade& cascade = cascades.cascades[index];
        shadow.view_projection[index] = cascade.view_projection;
        shadow.split_distances[index] = cascade.far_distance;
        shadow.inverse_extents[index] = cascade.inverse_extent;
        shadow.transition_widths[index] = cascade.transition_width;
        shadow.depth_bias[index] = cascade.depth_bias;
        shadow.normal_offsets[index] = cascade.normal_offset;
    }
    return shadow;
}

// Adds a light and the views that cast its shadows, from the given tile on.
void AddShadowedLight(ColorDevice& device, const FrameLight& light,
    std::span<const FrameLight> views, std::uint32_t first_tile,
    std::uint32_t projected_material = R5GameplayInvalidIndex, bool whole_maps = false)
{
    R5GpuLightRecord record;
    record.position_and_range = {
        light.position[0], light.position[1], light.position[2], light.range};
    record.direction_and_cone = {
        light.direction[0], light.direction[1], light.direction[2], light.cone};
    record.color_and_specular = {light.color[0], light.color[1], light.color[2],
        r4::specular_strength({light.color[0], light.color[1], light.color[2]})};
    record.type = static_cast<std::uint32_t>(light.type);
    record.projection_index = static_cast<std::uint32_t>(device.local_shadows.size());
    record.projected_material = projected_material;
    for (const FrameLight& view : views)
    {
        constexpr std::uint32_t Size = 512;
        const SpotShadowTile tile = {
            first_tile + 1, first_tile / 4, first_tile % 4 * Size, 0, Size};
        R5SpotProjection projection = r4_spot_projection(view);
        projection.read_share = whole_maps ? 1.f : r5_read_share(projection, Size);
        device.local_shadows.push_back(
            r5_local_shadow_record(projection, &tile, R5ShadowRedrawAll,
                static_cast<std::uint32_t>(device.local_shadows.size())));
        ++first_tile;
    }
    device.shadow_maps = static_cast<std::uint32_t>(device.local_shadows.size());
    device.lights.push_back(record);
    device.frame.renderer_settings0[0] = static_cast<std::uint32_t>(device.lights.size());
}

void AddSpot(ColorDevice& device, FrameLight light, std::uint32_t tile,
    std::uint32_t projected_material)
{
    light.type = FrameLightType::Spot;
    AddShadowedLight(device, light, std::span(&light, 1), tile, projected_material);
}

void SpotLightsMatchR4AndDoNotLeak()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    constexpr std::array<float, 4> Beam = {.8f, .4f, .6f, .2f};
    const std::uint32_t projected = device.core.create_sampled_opaque_material(
        device.create_solid({Beam[0], Beam[1], Beam[2]}, false, Beam[3])).slot;
    // Above and to the right of the camera; both look along +z.
    FrameLight lamp;
    lamp.position[0] = .6f;
    lamp.position[1] = .3f;
    lamp.position[2] = -1.f;
    lamp.direction[1] = 0.f;
    lamp.direction[2] = 1.f;
    lamp.range = 4.f;
    lamp.cone = 1.4f;
    lamp.color[0] = 1.f;
    lamp.color[1] = .9f;
    lamp.color[2] = .7f;
    const auto begin = [&] {
        device.set_environment(scene);
        device.local_shadows.clear();
        device.shadow_maps = 0;
        device.draws.clear();
        device.add_draw(opaque, scene.depth, PackedTowardCamera,
            R5GameplayShaderFamily::RigidOpaque);
    };
    // A wall across the light, at a depth and between two values of x.
    const auto add_wall = [&](float depth, float left, float right) {
        device.add_draw(opaque, depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
        device.triangles.back()[0].position = {left, -9.f, depth};
        device.triangles.back()[1].position = {right, -9.f, depth};
        device.triangles.back()[2].position = {(left + right) / 2.f, 60.f, depth};
    };
    const auto expect = [&](const std::string& name, const Pixel& where,
                            const std::vector<std::pair<FrameLight, std::array<float, 4>>>& lit) {
        r4::Scene expected = scene;
        for (const auto& [light, beam] : lit)
        {
            expected.lights.push_back({{light.position[0], light.position[1], light.position[2]},
                light.range, {light.color[0], light.color[1], light.color[2]}, beam});
        }
        device.expect(name, where, r4::surface(expected, where.position(scene.depth)));
    };

    begin();
    AddSpot(device, lamp, 0, projected);
    expect("spot through its texture", pixel, {{lamp, Beam}});
    expect("outside the cone of a spot", {4, 90}, {});

    // The ray from the lamp to the pixel passes x = .12 at z = .2 and x = .4 at
    // z = -.5, which is behind the camera.
    begin();
    add_wall(.2f, .06f, .4f);
    AddSpot(device, lamp, 0, projected);
    expect("wall between lamp and ground", pixel, {});
    begin();
    add_wall(-.5f, .2f, .59f);
    AddSpot(device, lamp, 0, projected);
    expect("wall behind the camera", pixel, {});
    begin();
    add_wall(.9f, -9.f, 9.f);
    AddSpot(device, lamp, 0, projected);
    expect("wall behind the ground", pixel, {{lamp, Beam}});

    // Each light has its own tile.
    FrameLight other = lamp;
    other.position[0] = -.6f;
    other.color[0] = .3f;
    begin();
    add_wall(.2f, .06f, .4f);
    AddSpot(device, other, 0, projected);
    AddSpot(device, lamp, 1, projected);
    expect("wall in front of the second lamp", pixel, {{other, Beam}});
    // This wall is beside the view of the first lamp, where its image would
    // reach into the tile of the second one.
    begin();
    add_wall(.2f, 2.6f, 3.9f);
    AddSpot(device, lamp, 0, projected);
    AddSpot(device, other, 1, projected);
    expect("wall beside both lamps", pixel, {{lamp, Beam}, {other, Beam}});

    // The texture stands upright: its first row is at the top of the beam.
    begin();
    const std::vector<std::array<float, 4>> rows = {{.9f, .1f, .1f, .5f}, {.1f, .9f, .1f, .5f},
        {.1f, .1f, .9f, .5f}, {.9f, .9f, .1f, .5f}};
    const std::uint32_t upright = device.core.create_sampled_opaque_material(
        device.create_texture(rows)).slot;
    AddSpot(device, lamp, 0, upright);
    const Pixel high = {160, 150};
    const float top = high.position(scene.depth)[1] - lamp.position[1];
    const float row = (.5f - top / (1.5f * r4_spot_projection([&] {
        FrameLight spot = lamp;
        spot.type = FrameLightType::Spot;
        return spot;
    }()).width_per_metre)) * 4.f - .5f;
    const auto first = static_cast<std::size_t>(row);
    std::array<float, 4> beam;
    for (std::size_t channel = 0; channel != beam.size(); ++channel)
        beam[channel] = std::lerp(rows[first][channel], rows[first + 1][channel],
            row - static_cast<float>(first));
    expect("texture of a spot stands upright", high, {{lamp, beam}});

    // Light that grazes the ground must not shadow the ground itself.
    FrameLight grazing = lamp;
    grazing.position[0] = 1.6f;
    grazing.position[1] = .05f;
    grazing.position[2] = .1f;
    grazing.direction[0] = -.97f;
    grazing.direction[2] = .2425f;
    begin();
    AddSpot(device, grazing, 0, projected);
    for (std::uint32_t x = 60; x <= 220; x += 16)
        expect("ground in grazing light", {x, 88}, {{grazing, Beam}});
}

// The features that share the settings of the frame and the bits of the draw
// flags with the shadow maps: SMAA and the light on moving objects.
void ShadowsWorkBesideSmaaAndLitObjects()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    device.set_environment(scene);
    device.images.smaa_area = device.create_solid({}, false, 0.f);
    device.images.smaa_search = device.create_solid({}, false, 0.f);
    device.frame.renderer_settings1[0] = 1;
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    const std::uint32_t projected = device.core.create_sampled_opaque_material(
        device.create_solid({1.f, 1.f, 1.f})).slot;
    device.add_draw(opaque, scene.depth, PackedTowardCamera,
        R5GameplayShaderFamily::RigidOpaque);
    // A character that keeps the first and the last lamp from the pixel.
    device.add_draw(opaque, .2f, PackedTowardCamera, R5GameplayShaderFamily::SkinnedOpaque,
        R5GameplayDrawObjectLight);
    device.triangles.back()[0].position = {.06f, -9.f, .2f};
    device.triangles.back()[1].position = {.4f, -9.f, .2f};
    device.triangles.back()[2].position = {.23f, 60.f, .2f};
    // Bits that must not reach the camera or the shadow maps.
    device.add_draw(opaque, .1f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
        R5GameplayDrawShadowOnly);
    device.triangles.back()[0].position = {-.02f, -.5f, .1f};
    device.triangles.back()[1].position = {.02f, -.5f, .1f};
    device.triangles.back()[2].position = {0.f, .5f, .1f};
    device.add_draw(opaque, .3f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
        R5GameplayDrawCameraOnly);
    device.triangles.back()[0].position = {-.5f, -9.f, .3f};
    device.triangles.back()[1].position = {-.03f, -9.f, .3f};
    device.triangles.back()[2].position = {-.26f, 60.f, .3f};
    r4::Scene expected = scene;
    for (std::uint32_t index = 0; index != 5; ++index)
    {
        const bool blocked = index == 0 || index == 4;
        FrameLight lamp;
        lamp.position[0] = blocked ? .6f : -.6f;
        lamp.position[1] = .1f * static_cast<float>(index);
        lamp.position[2] = -1.f;
        lamp.direction[1] = 0.f;
        lamp.direction[2] = 1.f;
        lamp.range = 4.f;
        lamp.cone = 1.4f;
        for (std::size_t channel = 0; channel != 3; ++channel)
            lamp.color[channel] = .1f + .05f * static_cast<float>(index + channel);
        AddSpot(device, lamp, index, projected);
        if (!blocked)
        {
            expected.lights.push_back({{lamp.position[0], lamp.position[1], lamp.position[2]},
                lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}});
        }
    }
    device.expect("five lamps, SMAA, and a lit character", pixel,
        r4::surface(expected, pixel.position(scene.depth)));
}

// A map that is not drawn again keeps its contents in every later frame, while
// the maps beside it change.
void ShadowMapsKeepTheirContents()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    device.set_environment(scene);
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    const std::uint32_t projected = device.core.create_sampled_opaque_material(
        device.create_solid({1.f, 1.f, 1.f})).slot;
    std::array<FrameLight, 2> lamps;
    lamps[0].position[0] = .6f;
    lamps[1].position[0] = -.6f;
    lamps[1].color[0] = .3f;
    r4::Scene expected = scene;
    for (std::size_t index = 0; index != lamps.size(); ++index)
    {
        FrameLight& lamp = lamps[index];
        lamp.position[2] = -1.f;
        lamp.direction[1] = 0.f;
        lamp.direction[2] = 1.f;
        lamp.range = 4.f;
        lamp.cone = 1.4f;
        AddSpot(device, lamp, static_cast<std::uint32_t>(index), projected);
        expected.lights.push_back({{lamp.position[0], lamp.position[1], lamp.position[2]},
            lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}});
    }
    const r4::Color both = r4::surface(expected, pixel.position(scene.depth));
    std::swap(expected.lights[0], expected.lights[1]);
    expected.lights.pop_back();
    const r4::Color second_only = r4::surface(expected, pixel.position(scene.depth));

    device.add_draw(opaque, scene.depth, PackedTowardCamera,
        R5GameplayShaderFamily::RigidOpaque);
    device.add_draw(opaque, .2f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
    device.triangles.back()[0].position = {.06f, -9.f, .2f};
    device.triangles.back()[1].position = {.4f, -9.f, .2f};
    device.triangles.back()[2].position = {.23f, 60.f, .2f};
    device.expect("map of a wall", pixel, second_only);

    // Without the wall, only the second map is drawn again.
    device.draws.pop_back();
    device.local_shadows[0].redraw = 0;
    for (int frame = 0; frame != 8; ++frame)
    {
        const std::array<int, 3> actual = device.render_pixel(pixel);
        Require(frame < 3 || device.matches(actual, second_only),
            "a kept shadow map lost its contents");
    }
    device.local_shadows[0].redraw = 1;
    device.expect("map drawn again without the wall", pixel, both);
}

std::vector<CapturedImage> CaptureFrame(ColorDevice& device)
{
    std::vector<CapturedImage> images;
    device.core.request_capture();
    device.render_image();
    Require(device.core.take_capture(images), "no capture");
    return images;
}

const CapturedImage& ImageOf(const std::vector<CapturedImage>& images, std::string_view source)
{
    const auto found = std::ranges::find(images, source, &CapturedImage::source);
    Require(found != images.end(), "the capture has no " + std::string(source));
    return *found;
}

// The faces of a point light are wider than what the pixels read. Old depths may stay beside
// that, and casters there may be missing, but the light must be the same.
void BordersOfLampMapsAreNotRead()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const auto material = device.core.create_sampled_opaque_material(texture);
    std::mt19937 random(23);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
    {
        Require(frame != 500, "the texture did not arrive");
        device.render_image();
    }
    const auto add_thing = [&](const std::array<float, 3>& center, float size, std::uint32_t flags) {
        device.add_draw(material, 1.f, 0xff000000u | random() % 0x1000000u,
            R5GameplayShaderFamily::RigidOpaque, flags);
        for (auto& vertex : device.triangles.back())
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
                vertex.position[axis] = center[axis] + between(-size, size);
        }
        device.draws.back().bounding_sphere = {center[0], center[1], center[2], size * 1.7321f};
    };
    std::size_t shaded = 0;
    for (int scene = 0; scene != 12; ++scene)
    {
        FrameLight lamp;
        lamp.type = FrameLightType::Point;
        lamp.range = between(4.f, 9.f);
        const std::array<float, 3> place = {between(-1.5f, 1.5f), between(-1.f, 1.f), between(3.f, 6.f)};
        std::ranges::copy(place, lamp.position);
        const auto light = [&](bool whole) {
            device.lights.clear();
            device.local_shadows.clear();
            AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), 0, R5GameplayInvalidIndex, whole);
        };
        // Something close to the lamp on all sides leaves its depth in the whole maps.
        device.draws.clear();
        device.triangles.clear();
        for (int thing = 0; thing != 60; ++thing)
            add_thing({place[0] + between(-.3f, .3f), place[1] + between(-.3f, .3f), place[2] + between(-.3f, .3f)},
                .4f, R5GameplayDrawShadowOnly);
        add_thing({0.f, 0.f, 9.f}, 20.f, 0);
        light(true);
        device.render_image();
        // Large surfaces around the lamp, and small things that cast shadows on them.
        device.draws.clear();
        device.triangles.clear();
        for (int thing = 0; thing != 30; ++thing)
            add_thing({between(-6.f, 6.f), between(-4.f, 4.f), between(2.f, 12.f)}, between(1.f, 6.f), 0);
        for (int thing = 0; thing != 300; ++thing)
            add_thing({place[0] + between(-3.f, 3.f), place[1] + between(-3.f, 3.f), place[2] + between(-3.f, 3.f)},
                between(.02f, .3f), R5GameplayDrawShadowOnly);
        light(false);
        const std::vector<CapturedImage> part = CaptureFrame(device);
        light(true);
        const std::vector<CapturedImage> whole = CaptureFrame(device);
        const std::vector<std::byte>& left = ImageOf(part, "gameplay_lighting.sceneColor").bytes;
        const std::vector<std::byte>& right = ImageOf(whole, "gameplay_lighting.sceneColor").bytes;
        Require(ImageOf(part, "gameplay_local_shadow_clear.depth").bytes !=
            ImageOf(whole, "gameplay_local_shadow_clear.depth").bytes, "the borders are the same");
        Require(left == right, "scene " + std::to_string(scene) + ": the light reads the borders of the maps");
        device.lights.clear();
        device.local_shadows.clear();
        device.shadow_maps = 0;
        device.frame.renderer_settings0[0] = 0;
        const std::vector<CapturedImage> dark = CaptureFrame(device);
        const std::vector<std::byte>& unlit = ImageOf(dark, "gameplay_lighting.sceneColor").bytes;
        for (std::size_t byte = 0; byte != left.size(); byte += left.size() / (std::size_t{Width} * Height))
            shaded += left[byte] != unlit[byte];
    }
    Log.write("lamp borders: " + std::to_string(shaded) + " pixels with light");
    Require(shaded > 400'000, "the lamps light too little");
}

// In the corners of their maps, lamps need nothing beyond their range. The light must be the
// same with all of it, also from things right at the end of the range.
void LampsNeedNothingBeyondTheirRange()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const auto material = device.core.create_sampled_opaque_material(texture);
    const std::uint32_t beam = device.core.create_sampled_opaque_material(
        device.create_solid({1.f, 1.f, 1.f})).slot;
    std::mt19937 random(29);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    for (int frame = 0; frame != 500 && (frame < 4 || device.core.sampled_images_loading()); ++frame)
        device.render_image();
    const auto add_thing = [&](const std::array<float, 3>& center, float size, std::uint32_t flags) {
        device.add_draw(material, 1.f, 0xff000000u | random() % 0x1000000u,
            R5GameplayShaderFamily::RigidOpaque, flags);
        for (auto& vertex : device.triangles.back())
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
                vertex.position[axis] = center[axis] + between(-size, size);
        }
        device.draws.back().bounding_sphere = {center[0], center[1], center[2], size * 1.7321f};
    };
    std::size_t shaded = 0, shadowed = 0;
    int smaller = 0;
    for (int scene = 0; scene != 16; ++scene)
    {
        const std::string name = "scene " + std::to_string(scene);
        FrameLight lamp;
        lamp.type = scene % 4 == 3 ? FrameLightType::Spot : FrameLightType::Point;
        lamp.cone = 1.9f;
        lamp.range = between(2.f, 9.f);
        const std::array<float, 3> place = {between(-1.5f, 1.5f), between(-1.f, 1.f), between(3.f, 6.f)};
        std::ranges::copy(place, lamp.position);
        // A campfire changes its range in each frame, and its maps keep a larger one.
        FrameLight view = lamp;
        view.range *= scene % 2 == 0 ? 1.f : between(1.f, 1.5f);
        const auto light = [&](bool all_casters) {
            device.lights.clear();
            device.local_shadows.clear();
            device.shadow_maps = 0;
            if (view.type == FrameLightType::Spot)
                AddShadowedLight(device, lamp, std::span(&view, 1), 0, beam);
            else
                AddShadowedLight(device, lamp, r4_point_shadow_faces(view), 0);
            // Without the distance, the far plane of each view alone decides.
            for (R5GpuLocalShadowRecord& map : device.local_shadows)
                map.far_distance = all_casters ? 1e6f : map.far_distance;
        };
        device.draws.clear();
        device.triangles.clear();
        for (int thing = 0; thing != 30; ++thing)
        {
            // One after the other: compilers evaluate the arguments of a call in different orders.
            const std::array<float, 3> center = {between(-6.f, 6.f), between(-4.f, 4.f), between(2.f, 12.f)};
            const float size = between(1.f, 6.f);
            add_thing(center, size, 0);
        }
        for (int thing = 0; thing != 900; ++thing)
        {
            // In all directions: inside the range, and right at its end or at that of the maps.
            std::array<float, 3> away = {between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)};
            const float length = std::hypot(away[0], away[1], away[2]) + 1e-3f;
            const float size = between(.01f, .08f) * lamp.range;
            const float distance = thing % 3 == 0 ? between(.2f, 2.f) * lamp.range :
                (thing % 3 == 1 ? lamp.range : view.range) + between(-2.f, 2.f) * size;
            for (std::size_t axis = 0; axis != 3; ++axis)
                away[axis] = place[axis] + away[axis] / length * distance;
            add_thing(away, size, R5GameplayDrawShadowOnly);
        }
        light(false);
        const std::vector<CapturedImage> near = CaptureFrame(device);
        light(true);
        const std::vector<CapturedImage> all = CaptureFrame(device);
        const std::vector<std::byte>& left = ImageOf(near, "gameplay_lighting.sceneColor").bytes;
        const std::vector<std::byte>& right = ImageOf(all, "gameplay_lighting.sceneColor").bytes;
        Require(left == right, name + ": something beyond the range of a lamp darkens its light");
        smaller += ImageOf(near, "gameplay_local_shadow_clear.depth").bytes !=
            ImageOf(all, "gameplay_local_shadow_clear.depth").bytes;
        // The lamp lights something, and the small things cast shadows.
        device.draws.resize(30);
        const std::vector<CapturedImage> bare = CaptureFrame(device);
        const std::vector<std::byte>& open = ImageOf(bare, "gameplay_lighting.sceneColor").bytes;
        device.lights.clear();
        device.local_shadows.clear();
        device.shadow_maps = 0;
        device.frame.renderer_settings0[0] = 0;
        const std::vector<CapturedImage> dark = CaptureFrame(device);
        const std::vector<std::byte>& unlit = ImageOf(dark, "gameplay_lighting.sceneColor").bytes;
        for (std::size_t byte = 0; byte != left.size(); byte += left.size() / (std::size_t{Width} * Height))
        {
            shaded += left[byte] != unlit[byte];
            shadowed += left[byte] != open[byte];
        }
    }
    Log.write("range of lamps: " + std::to_string(shaded) + " pixels with light, " +
        std::to_string(shadowed) + " in the shadow of small things, " + std::to_string(smaller) +
        " of 16 scenes with fewer casters");
    Require(shaded > 400'000 && shadowed > 10'000, "the lamps light or darken too little");
    Require(smaller >= 12, "the maps hold what lies beyond the range");
}

// What the G-buffer holds of a pixel; see surface.hlsl.
struct StoredSurface
{
    std::array<double, 3> normal, receiver;
    int hemi, material, light;
};

StoredSurface ReadSurface(
    const CapturedImage& normals, const CapturedImage& materials, std::size_t pixel)
{
    const auto half = [&](std::size_t index) {
        std::uint16_t value;
        std::memcpy(&value, normals.bytes.data() + pixel * 4 + index * 2, sizeof(value));
        const int exponent = value >> 10 & 31;
        const double magnitude = std::ldexp(
            (value & 0x3ff) + (exponent != 0 ? 1024 : 0), std::max(exponent, 1) - 25);
        return (value & 0x8000) != 0 ? -magnitude : magnitude;
    };
    const auto byte = [&](std::size_t channel) {
        return std::to_integer<int>(materials.bytes[pixel * 4 + channel]);
    };
    const auto direction = [](double x, double y) {
        std::array<double, 3> result = {x, y, 1. - std::abs(x) - std::abs(y)};
        if (result[2] < 0.)
        {
            result[0] = (1. - std::abs(y)) * (x >= 0. ? 1. : -1.);
            result[1] = (1. - std::abs(x)) * (y >= 0. ? 1. : -1.);
        }
        const double length = std::hypot(result[0], result[1], result[2]);
        for (double& axis : result)
            axis /= length;
        return result;
    };
    return {direction(half(0), half(1)), direction((byte(0) - 127) / 127., (byte(1) - 127) / 127.),
        byte(2), byte(3) & 31, byte(3) >> 5};
}

// Whether the frame draws the shadow map with each state.
std::array<bool, R5ShadowViewStates> DrawnShadowViews(const std::vector<CapturedImage>& images)
{
    const CapturedImage& views = ImageOf(images, R5CapturedShadowViews);
    std::array<std::array<std::uint32_t, 2>, R5ShadowViewStates> states;
    Require(views.bytes.size() == sizeof(states), "the states of the shadow maps have a wrong size");
    std::memcpy(states.data(), views.bytes.data(), sizeof(states));
    std::array<bool, R5ShadowViewStates> drawn;
    std::ranges::transform(states, drawn.begin(),
        [](const auto& state) { return state[0] != 0 && state[1] != 0; });
    return drawn;
}

int DrawnShadowMaps(ColorDevice& device)
{
    return static_cast<int>(std::ranges::count(DrawnShadowViews(CaptureFrame(device)), true));
}

// The shadows of what never moves in the level stay in an image of their own while the rest
// of a map is drawn again. The result must be that of a new map, in each texel.
void LevelShadowsStayWhileOthersMove()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    device.set_environment(scene);
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    // Cut out by its alpha, so that it goes the way of leaves.
    std::vector<std::array<float, 4>> rows;
    for (int row = 0; row != 16; ++row)
        rows.push_back({.5f, .5f, .5f, row % 2 == 0 ? 1.f : 0.f});
    const auto leaves = device.core.create_sampled_opaque_material(
        device.create_texture(rows), {}, R4MaterialRecipe::AlphaTest);
    FrameLight lamp;
    lamp.position[0] = .6f;
    lamp.position[2] = -1.f;
    lamp.direction[1] = 0.f;
    lamp.direction[2] = 1.f;
    lamp.range = 4.f;
    lamp.cone = 1.4f;
    AddSpot(device, lamp, 0, device.core.create_sampled_opaque_material(
        device.create_solid({1.f, 1.f, 1.f})).slot);

    using Corners = std::array<std::array<float, 2>, 3>;
    const auto add = [&](SampledOpaqueMaterialHandle material, float depth, const Corners& corners,
                         std::uint32_t flags) {
        device.add_draw(material, depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
            flags, corners);
        for (std::size_t corner = 0; corner != 3; ++corner)
            device.triangles.back()[corner].uv0 = {corners[corner][0] * 3.f, corners[corner][1] * 3.f};
    };
    // What belongs to the level has a mesh of its own, which the scene does not build anew.
    const auto level_mesh = [&](float depth, const Corners& corners) {
        std::array<VertexPositionTexcoord, 3> vertices;
        for (std::size_t corner = 0; corner != 3; ++corner)
            vertices[corner] = {{corners[corner][0], corners[corner][1], depth},
                {corners[corner][0] * 3.f, corners[corner][1] * 3.f}};
        constexpr std::array<std::uint32_t, 6> both = {0, 1, 2, 0, 2, 1};
        return device.core.create_static_mesh(make_static_mesh_data(
            vertices.data(), vertices.size(), both.data(), both.size()));
    };
    const MeshHandle wall = level_mesh(.2f, {{{.06f, -9.f}, {.4f, -9.f}, {.23f, 60.f}}});
    const MeshHandle fence = level_mesh(.25f, {{{-.3f, -.6f}, {.05f, -.6f}, {-.1f, .5f}}});
    const MeshHandle tree = level_mesh(.3f, {{{.5f, -.5f}, {.7f, -.5f}, {.6f, .5f}}});
    const auto add_level = [&](MeshHandle mesh, SampledOpaqueMaterialHandle material,
                               R5GameplayShaderFamily family = R5GameplayShaderFamily::RigidOpaque) {
        R5GameplayDrawInput draw = Device::draw(mesh.slot, material.slot);
        draw.index_count = 6;
        draw.family = family;
        draw.flags = R5GameplayDrawLevel;
        device.draws.push_back(draw);
    };
    enum Without { Nothing, Wall, Tree };
    // The ground, a wall and a fence of the level, a tree in the wind, and two things that move.
    const auto fill = [&](float step, Without without = Nothing) {
        device.draws.clear();
        device.triangles.clear();
        add(opaque, scene.depth, {{{-1, -1}, {3, -1}, {-1, 3}}}, 0);
        if (without != Wall)
            add_level(wall, opaque);
        add_level(fence, leaves);
        if (without != Tree)
            add_level(tree, opaque, R5GameplayShaderFamily::Tree);
        add(opaque, .1f, {{{step, .1f}, {step + .2f, .1f}, {step + .1f, .6f}}}, 0);
        add(leaves, .15f, {{{step - .2f, -.7f}, {step, -.7f}, {step - .1f, -.2f}}}, 0);
    };
    const auto atlas = [&](std::uint32_t redraw) {
        device.local_shadows[0].redraw = redraw;
        return ImageOf(CaptureFrame(device), "gameplay_local_shadow_clear.depth").bytes;
    };
    fill(0.f);
    for (int frame = 0; frame != 500 && (frame < 4 || device.core.sampled_images_loading()); ++frame)
        device.render_image();
    std::vector<std::byte> last;
    for (int index = 0; index != 6; ++index)
    {
        fill(-.4f + .17f * static_cast<float>(index));
        atlas(R5ShadowRedrawAll);
        fill(-.35f + .17f * static_cast<float>(index));
        const auto kept = atlas(R5ShadowRedraw);
        Require(kept == atlas(R5ShadowRedrawAll), "a kept level gives another map than a new one");
        Require(kept != last, "nothing moves in the map");
        Require(kept == atlas(0), "a map changes without a reason");
        last = kept;
    }

    // The wall stays until the level is drawn again, but the tree does not.
    fill(.5f);
    const auto complete = atlas(R5ShadowRedrawAll);
    const r4::Color dark = r4::surface(scene, pixel.position(scene.depth));
    Require(device.matches(device.render_pixel(pixel), dark), "the wall casts no shadow");
    fill(.5f, Wall);
    const auto without_wall = atlas(R5ShadowRedraw);
    Require(without_wall == complete, "the wall was not kept");
    Require(atlas(R5ShadowRedrawAll) != complete, "the wall stays for ever");
    fill(.5f);
    atlas(R5ShadowRedrawAll);
    fill(.5f, Tree);
    const auto without_tree = atlas(R5ShadowRedraw);
    Require(without_tree != complete && without_tree == atlas(R5ShadowRedrawAll),
        "a tree that sways was kept");

    // A lamp waits while the camera sees nothing that it lights. Its level does not wait,
    // because later frames have no walls for it.
    fill(.5f, Wall);
    atlas(R5ShadowRedrawAll);
    fill(.5f);
    for (R5GameplayDrawInput& draw : device.draws)
        draw.flags |= R5GameplayDrawShadowOnly;
    const auto waiting = atlas(R5ShadowRedrawAll);
    atlas(R5ShadowRedraw);
    Require(atlas(0) == waiting && waiting != complete, "a hidden lamp draws its map");
    fill(.5f, Wall);
    Require(atlas(0) == complete, "a map that waited lost the level");

    // The camera and the sun leave out the wall, but the lamp has asked for it.
    fill(.5f);
    const std::uint32_t before = device.draws[1].flags;
    device.draws[1].flags = before | R5GameplayDrawCameraOnly;
    Require(atlas(R5ShadowRedrawAll) != complete, "a wall without a shadow has one");
    device.draws[1].flags = before | R5GameplayDrawCameraOnly | R5GameplayDrawShadowOnly;
    Require(atlas(R5ShadowRedrawAll) == complete, "a wall is missing that only the lamp needs");
    // The picture of a distant tree turns with the camera, and a map stays.
    fill(.5f);
    device.draws.push_back(device.draws.back());
    device.draws.back().family = R5GameplayShaderFamily::Lod;
    device.draws.back().world[12] += .2f;
    Require(atlas(R5ShadowRedrawAll) == complete, "the picture of a tree casts the shadow of a lamp");
}

// What only lamps have asked for comes and goes with the maps that are drawn.
void TheSunIgnoresWhatOnlyLampsNeed()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    device.set_environment(scene);
    device.sun_shadow = SunShadow(scene, .66f, r5_sun_quality(R5SunQuality::High, 2048));
    const auto material = device.core.create_sampled_opaque_material(device.create_solid(scene.albedo));
    const auto maps = [&](std::optional<std::uint32_t> flags) {
        device.draws.clear();
        device.triangles.clear();
        device.add_draw(material, scene.depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, 0);
        if (flags)
        {
            device.add_draw(material, scene.depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, *flags);
            for (auto& vertex : device.triangles.back())
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    vertex.position[axis] = vertex.position[axis] * .3f - scene.sun_direction[axis];
            }
        }
        const std::vector<CapturedImage> images = CaptureFrame(device);
        std::vector<std::byte> bytes;
        for (int map = 0; map != 3; ++map)
        {
            const auto& image = ImageOf(images, "gameplay_sun_shadow_opaque" + std::to_string(map) + ".depth").bytes;
            bytes.insert(bytes.end(), image.begin(), image.end());
        }
        return bytes;
    };
    for (int frame = 0; frame != 500 && (frame < 4 || device.core.sampled_images_loading()); ++frame)
        maps({});
    const std::vector<std::byte> alone = maps({});
    Require(maps(R5GameplayDrawShadowOnly) != alone, "the caster is not in the maps of the sun");
    Require(maps(R5GameplayDrawShadowOnly | R5GameplayDrawCameraOnly) == alone,
        "the sun sees a caster that only lamps need");
}

// The search for the shadow maps that a frame needs leaves out most of the pixels. Here the
// CPU looks at all of them, in random scenes with lamps, small things, and hands.
void ShadowViewsMatchTheirPixels()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    const auto material = device.core.create_sampled_opaque_material(device.create_solid({.5f, .5f, .5f}));

    std::mt19937 random(3);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    using Vector = std::array<double, 3>;
    const auto dot = [](const Vector& a, const Vector& b) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const auto unproject = [](const std::array<float, 16>& matrix, double x, double y, double depth) {
        Vector result;
        const auto row = [&](int index) {
            return matrix[index * 4] * x + matrix[index * 4 + 1] * y +
                matrix[index * 4 + 2] * (1. - depth) + matrix[index * 4 + 3];
        };
        for (int axis = 0; axis != 3; ++axis)
            result[axis] = row(axis) / row(3);
        return result;
    };

    int needed_views = 0, waiting_views = 0, rare_views = 0;
    for (int scene = 0; scene != 40; ++scene)
    {
        device.draws.clear();
        device.triangles.clear();
        device.lights.clear();
        device.local_shadows.clear();
        const auto add_thing = [&](const Vector& center, float size, bool hands) {
            device.add_draw(material, 1.f, 0xff000000u | random() % 0x1000000u,
                R5GameplayShaderFamily::RigidOpaque, hands ?
                    static_cast<std::uint32_t>(RenderDomain::Hud) : 0U);
            for (auto& vertex : device.triangles.back())
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    vertex.position[axis] = static_cast<float>(center[axis]) + between(-size, size);
                vertex.position[2] = std::max(vertex.position[2], .2f);
            }
        };
        const auto place = [&](float x, float y, float z) { return Vector{x * z, y * z, z}; };
        // Some large things, and many of a few pixels, each with another one or a part of
        // the hands before it. Every second scene has only the small ones.
        for (int thing = 0; scene % 2 == 0 && thing != 12; ++thing)
        {
            const float z = between(1.f, 30.f);
            add_thing(place(between(-1.6f, 1.6f), between(-.9f, .9f), z), z * between(.05f, 1.f), false);
        }
        std::vector<Vector> small;
        for (int thing = 0; thing != 120; ++thing)
        {
            const float x = between(-1.5f, 1.5f), y = between(-.85f, .85f), z = between(5.f, 30.f);
            add_thing(small.emplace_back(place(x, y, z)), z * .006f, false);
            const float near = between(.4f, 3.f);
            const Vector before = place(x + between(-.006f, .006f), y + between(-.006f, .006f), near);
            add_thing(before, near * .006f, thing % 3 == 0);
            if (thing % 3 == 0)
                small.push_back(before);
        }
        std::vector<FrameLight> lamps;
        for (int index = 0; index != 13; ++index)
        {
            FrameLight& lamp = lamps.emplace_back();
            lamp.type = index < 9 ? FrameLightType::Point : FrameLightType::Spot;
            lamp.range = std::exp(between(-1.f, scene % 2 == 0 ? 2.5f : 1.f));
            float length = 0.f;
            for (float& axis : lamp.direction)
            {
                axis = between(-1.f, 1.f);
                length += axis * axis;
            }
            const Vector& lit = small[random() % small.size()];
            const float away = index % 3 == 0 ? .02f : between(.2f, .8f);
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                lamp.direction[axis] /= std::sqrt(length);
                lamp.position[axis] = static_cast<float>(lit[axis]) -
                    lamp.direction[axis] * lamp.range * away + between(-.02f, .02f);
            }
            lamp.cone = between(.3f, 2.2f);
            const auto tile = static_cast<std::uint32_t>(device.local_shadows.size() % 2);
            if (lamp.type == FrameLightType::Point)
                AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), tile);
            else
                AddShadowedLight(device, lamp, std::span(&lamp, 1), tile);
        }

        const std::vector<CapturedImage> images = CaptureFrame(device);
        const auto drawn = DrawnShadowViews(images);
        const CapturedImage& depths = ImageOf(images, "gameplay_near_solid_depth.depth");
        const CapturedImage& normals = ImageOf(images, "gameplay_rigid.normal");
        const CapturedImage& materials = ImageOf(images, "gameplay_rigid.material");
        // Pixels that need a view for certain, and those that may, because of rounding.
        std::array<int, R5ShadowViewStates> certain = {};
        std::array<int, R5ShadowViewStates> possible = {};
        for (std::size_t pixel = 0; pixel != std::size_t{Width} * Height; ++pixel)
        {
            float depth;
            std::memcpy(&depth, depths.bytes.data() + pixel * 4, sizeof(depth));
            if (depth >= 1.f)
                continue;
            const double x = (static_cast<double>(pixel % Width) + .5) / Width * 2. - 1.;
            const double y = (static_cast<double>(pixel / Width) + .5) / Height * 2. - 1.;
            const StoredSurface surface = ReadSurface(normals, materials, pixel);
            const Vector position = depth < .02f ?
                unproject(device.frame.inverse_hud_view_projection, x, y, depth / .02) :
                unproject(device.frame.inverse_view_projection, x, y, depth);
            std::size_t view = 0;
            for (const FrameLight& lamp : lamps)
            {
                const std::size_t first = view;
                view += lamp.type == FrameLightType::Point ? 6 : 1;
                const Vector ray = {position[0] - lamp.position[0], position[1] - lamp.position[1],
                    position[2] - lamp.position[2]};
                const double distance = std::sqrt(dot(ray, ray));
                const double facing = -std::min(dot(surface.normal, ray), dot(surface.receiver, ray)) / distance;
                const auto count = [&](std::size_t index, double inside) {
                    // How far the pixel is inside all limits.
                    const double margin = std::min({1. - distance / (lamp.range * .95), facing, inside});
                    certain[index] += margin > .003;
                    possible[index] += margin > -.003;
                };
                if (distance > lamp.range)
                    continue;
                if (lamp.type == FrameLightType::Spot)
                {
                    const Vector axis = {lamp.direction[0], lamp.direction[1], lamp.direction[2]};
                    count(first, dot(ray, axis) / distance - std::cos(lamp.cone * .5));
                    continue;
                }
                for (std::size_t face = 0; face != 6; ++face)
                {
                    const std::size_t axis = face / 2;
                    const double along = face % 2 == 0 ? ray[axis] : -ray[axis];
                    count(first + face, (along - std::max(std::abs(ray[(axis + 1) % 3]),
                        std::abs(ray[(axis + 2) % 3]))) / distance);
                }
            }
        }
        for (std::size_t view = 0; view != device.local_shadows.size(); ++view)
        {
            const std::string name = "scene " + std::to_string(scene) + ", view " + std::to_string(view) +
                " with " + std::to_string(certain[view]) + " pixels";
            Require(drawn[view] || certain[view] == 0, name + " has no shadow map");
            Require(!drawn[view] || possible[view] != 0, name + " draws a map for nothing");
            needed_views += drawn[view];
            waiting_views += !drawn[view];
            rare_views += drawn[view] && possible[view] < 20;
        }
    }
    Log.write("shadow views: " + std::to_string(needed_views) + " needed, " +
        std::to_string(waiting_views) + " not, " + std::to_string(rare_views) + " for a few pixels");
    Require(needed_views > 200 && waiting_views > 200 && rare_views > 10, "the scenes test too little");
}

// Near leaves and solids are drawn in two passes, which compare their depths: a position that is not
// the same in both leaves a hole. One pass for all of them must give the same G-buffer.
void SurfacesLookTheSameInEveryOrder()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    // Far from the origin, where positions are least precise.
    constexpr std::array<float, 3> Camera = {-1199.3f, -18.7f, 857.4f};
    device.frame.hud_view_projection = device.frame.view_projection;
    for (std::size_t row = 0; row != 4; ++row)
    {
        for (std::size_t axis = 0; axis != 3; ++axis)
            device.frame.view_projection[row * 4 + 3] -=
                device.frame.view_projection[row * 4 + axis] * Camera[axis];
    }
    std::ranges::copy(Camera, device.frame.camera_position.begin());

    std::mt19937 random(11);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::vector<TextureHandle> textures;
    // Round leaves with all their mips.
    const auto leaf_texture = [&](const r4::Color& color) {
        constexpr std::uint32_t Size = 64;
        std::vector<float> alpha(Size * Size);
        for (std::uint32_t texel = 0; texel != alpha.size(); ++texel)
        {
            const float x = static_cast<float>(texel % Size % 16) - 7.5f;
            const float y = static_cast<float>(texel / Size % 16) - 7.5f;
            alpha[texel] = x * x + y * y < 40.f ? 1.f : 0.f;
        }
        R5PreparedSampledImage image;
        image.width = image.height = Size;
        image.mip_levels = 7;
        image.array_layers = 1;
        for (std::uint32_t mip = 0; mip != image.mip_levels; ++mip)
        {
            const std::uint32_t size = Size >> mip;
            image.subresources.push_back({.mip_level = mip, .width = size, .height = size,
                .data_offset = image.data.size(), .data_size = std::size_t{4} * size * size});
            for (std::uint32_t texel = 0; texel != size * size; ++texel)
            {
                for (const float channel : color)
                    image.data.push_back(Unorm(channel));
                image.data.push_back(Unorm(alpha[texel]));
            }
            std::vector<float> smaller(size * size / 4);
            for (std::uint32_t texel = 0; texel != smaller.size(); ++texel)
            {
                const std::uint32_t corner = texel / (size / 2) * 2 * size + texel % (size / 2) * 2;
                smaller[texel] = (alpha[corner] + alpha[corner + 1] + alpha[corner + size] +
                    alpha[corner + size + 1]) / 4.f;
            }
            alpha = std::move(smaller);
        }
        textures.push_back(device.core.reserve_sampled_image({.format = TextureFormat::Rgba8Unorm,
            .width = Size, .height = Size, .mip_levels = image.mip_levels, .array_layers = 1}));
        Require(device.core.enqueue_sampled_image(textures.back(), std::move(image)),
            "texture upload was not queued");
        return textures.back();
    };
    using enum R4MaterialRecipe;
    const auto material = [&](TextureHandle texture, R4MaterialRecipe recipe,
                              const R4MaterialTextures& surface = {}) {
        const auto created = device.core.create_sampled_opaque_material(texture, {}, recipe, surface);
        Require(valid_handle_value(created), "material was not created");
        return created.slot;
    };
    std::vector<std::uint32_t> trees;
    for (const r4::Color& color : {r4::Color{.1f, .5f, .3f}, {.5f, .5f, .1f}, {.2f, .3f, .6f}})
        trees.push_back(material(leaf_texture(color), TreeWindBlend));
    const TextureHandle leaf = leaf_texture({.7f, .4f, .2f});
    const std::uint32_t fence = material(leaf, AlphaTest);
    const std::uint32_t far_tree = material(leaf, Lod);
    // Never visible, but at the same depth as a leaf.
    textures.push_back(device.create_solid({1.f, 0.f, 0.f}, false, 0.f));
    const std::uint32_t nothing = material(textures.back(), TreeWindBlend);
    textures.push_back(device.create_solid({.5f, .5f, .5f}));
    const std::uint32_t wall = material(textures.back(), Opaque);
    R4MaterialTextures relief;
    relief.steep_parallax = true;
    relief.handles[static_cast<std::size_t>(R4SurfaceTexture::Bump)] = textures.back();
    std::vector<std::array<float, 4>> heights;
    for (int row = 0; row != 64; ++row)
        heights.push_back({.5f, .5f, .5f, row % 16 < 8 ? 1.f : 0.f});
    textures.push_back(device.create_texture(heights));
    relief.handles[static_cast<std::size_t>(R4SurfaceTexture::BumpError)] = textures.back();
    const std::uint32_t relief_fence = material(leaf, AlphaTest, relief);

    std::list<std::vector<R5CanonicalVertex>> vertices;
    std::list<std::vector<std::uint32_t>> indices;
    // Loose triangles that fill a ball at this distance from the camera to its surface.
    // A mesh of the level comes from its own memory, as almost all solid surfaces do.
    const auto add_ball = [&](std::uint32_t used, R5GameplayShaderFamily family, float distance,
                              std::uint32_t flags = 0, bool level_mesh = false) {
        const float radius = between(.2f, .6f) * (distance + 1.f), size = radius * between(.2f, .8f);
        const std::array<float, 3> aim = {between(-1.f, 1.f), between(-.5f, .5f), 1.f};
        const float length = std::sqrt(aim[0] * aim[0] + aim[1] * aim[1] + 1.f);
        const float turn = between(0.f, 6.f), sine = std::sin(turn), cosine = std::cos(turn);
        R5GameplayDrawInput draw;
        draw.world = {cosine, 0.f, -sine, 0.f, 0.f, 1.f, 0.f, 0.f, sine, 0.f, cosine, 0.f, 0.f, 0.f, 0.f, 1.f};
        const bool hands = (flags & R5GameplayDrawDomainMask) != 0;
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            draw.bounding_sphere[axis] = draw.world[12 + axis] =
                Camera[axis] + aim[axis] / length * (distance + radius);
        }
        draw.bounding_sphere[3] = radius;
        auto& points = vertices.emplace_back();
        auto& order = indices.emplace_back();
        const float repeats = between(.5f, 6.f);
        for (int triangle = 0; triangle != 40; ++triangle)
        {
            const std::array<float, 3> center = {between(-1.f, 1.f), between(-1.f, 1.f), between(-1.f, 1.f)};
            for (int corner = 0; corner != 3; ++corner)
            {
                R5CanonicalVertex& vertex = points.emplace_back();
                for (std::size_t axis = 0; axis != 3; ++axis)
                    vertex.position[axis] =
                        (center[axis] * (radius - size) + between(-size, size)) * .55f;
                vertex.uv0 = {between(0.f, repeats), between(0.f, repeats)};
                vertex.lod_uv1 = {between(0.f, repeats), between(0.f, repeats)};
                vertex.tangent_lod_factor = 0x608080ffU;
                vertex.vegetation_rigidity = between(0.f, 1.f);
                order.push_back(static_cast<std::uint32_t>(points.size() - 1));
            }
        }
        draw.previous_world = draw.world;
        draw.material_index = used;
        draw.index_count = static_cast<std::uint32_t>(order.size());
        draw.family = family;
        draw.flags = flags;
        if (level_mesh)
        {
            std::vector<VertexTree> packed(points.size());
            for (std::size_t point = 0; point != points.size(); ++point)
            {
                std::ranges::copy(points[point].position, packed[point].position);
                packed[point].texcoord[2] = static_cast<std::int16_t>(
                    std::lround(points[point].vegetation_rigidity * 2048.f));
            }
            const MeshHandle mesh = device.core.create_static_mesh(make_typed_static_mesh_data(
                packed.data(), packed.size(), order.data(), order.size(), vertex_tree_layout()));
            Require(valid_handle_value(mesh), "the mesh was not created");
            draw.geometry_index = mesh.slot;
        }
        else
        {
            draw.dynamic_canonical_vertices = points;
            draw.dynamic_indices = order;
        }
        draw.vegetation_color_scale[3] = 1.f;
        if (hands)
            draw.bounding_sphere[3] = -1.f;
        device.draws.push_back(draw);
    };

    const auto near_pixels = [&](const std::vector<CapturedImage>& images, bool leaves) {
        // The leaves of a tree at 40 m begin about here.
        const auto& matrix = device.frame.hud_view_projection;
        const float limit = matrix[10] + matrix[11] / 30.f;
        const CapturedImage& depths = ImageOf(images, "gameplay_near_solid_depth.depth");
        const CapturedImage& albedos = ImageOf(images, "gameplay_rigid.albedo");
        int count = 0;
        for (std::size_t pixel = 0; pixel != std::size_t{Width} * Height; ++pixel)
        {
            float depth;
            std::memcpy(&depth, depths.bytes.data() + pixel * 4, sizeof(depth));
            const auto* color = albedos.bytes.data() + pixel * 4;
            count += depth < limit && (color[0] != color[1]) == leaves;
        }
        return count;
    };
    int leaf_pixels = 0, solid_pixels = 0;
    for (int scene = 0; scene != 9; ++scene)
    {
        if (device.core.set_texture_filter(scene % 2 == 0 ? 8.f : 1.f, std::array{-.5f, 0.f, 1.f}[scene / 3]))
            device.publish_graph();
        device.frame.wind_direction_and_strength = {between(-.3f, .3f), 0.f, between(-.3f, .3f), 1.f};
        device.frame.vegetation_wave = {between(.1f, 2.f), between(.1f, 2.f), between(.1f, 2.f), between(0.f, 9.f)};
        device.draws.clear();
        vertices.clear();
        indices.clear();
        // In the order of the passes, because the last one of equal depths wins. Fewer than
        // the 64 of one group of the cull shader, which keeps their order.
        using enum R5GameplayShaderFamily;
        for (int index = 0; index != 10; ++index)
            add_ball(wall, RigidOpaque, between(5.f, 80.f), 0, index % 2 == 0);
        for (int index = 0; index != 4; ++index)
            add_ball(wall, Tree, between(2.f, 60.f), 0, index % 2 == 0);
        add_ball(wall, RigidOpaque, .5f, static_cast<std::uint32_t>(RenderDomain::Hud));
        const auto add_leaves = [&](float nearest, float farthest) {
            for (int index = 0; index != 14; ++index)
            {
                const float distance = nearest * std::pow(farthest / nearest, between(0.f, 1.f));
                if (index % 4 == 3)
                {
                    add_ball(fence, RigidOpaque, distance, R5GameplayDrawNear);
                    continue;
                }
                add_ball(trees[index % 3], Tree, distance, index % 5 == 0 ? R5GameplayDrawTreeStatic : 0);
                if (index % 3 == 0)
                {
                    device.draws.push_back(device.draws.back());
                    device.draws.back().material_index = nothing;
                }
            }
        };
        add_leaves(1.5f, 39.9f);
        add_leaves(40.1f, 80.f);
        const std::size_t relief = device.draws.size();
        add_ball(relief_fence, RigidOpaque, between(1.f, 6.f), R5GameplayDrawNear);
        add_ball(far_tree, R5GameplayShaderFamily::Lod, between(5.f, 30.f));
        add_ball(fence, RigidOpaque, .5f, static_cast<std::uint32_t>(RenderDomain::Hud));
        Require(device.draws.size() <= 64, "too many draws to keep their order");

        for (int frame = 0; frame != 500 && !std::ranges::all_of(textures, [&](TextureHandle texture) {
                 return device.core.sampled_image_ready(texture); }); ++frame)
            device.render_image();
        device.render_image();
        std::vector<CapturedImage> shipped = CaptureFrame(device);
        leaf_pixels += near_pixels(shipped, true);
        solid_pixels += near_pixels(shipped, false);
        // Near leaves and solids in one pass, and far leaves in the order of the culling.
        for (const Shaders shaders : {Shaders::WithoutNearLeaves, Shaders::WithoutNearSolids,
                 Shaders::WithoutLeafOrder})
        {
            if (shaders == Shaders::WithoutLeafOrder)
            {
                // The software driver computes no relief for pixels that something nearer
                // hides, and their neighbours then get a wrong mip. So a few pixels of such
                // surfaces depend on every order there.
                device.publish_graph();
                device.draws.erase(device.draws.begin() + static_cast<std::ptrdiff_t>(relief));
                shipped = CaptureFrame(device);
            }
            device.publish_graph(shaders);
            const std::vector<CapturedImage> other = CaptureFrame(device);
            for (const char* source : {"gameplay_near_solid_depth.depth", "gameplay_rigid.albedo",
                     "gameplay_rigid.normal", "gameplay_rigid.material"})
            {
                const auto& left = ImageOf(shipped, source).bytes;
                const auto& right = ImageOf(other, source).bytes;
                Require(left.size() == right.size(), "the images have different sizes");
                const std::size_t pixel_size = left.size() / (std::size_t{Width} * Height);
                int different = 0;
                for (std::size_t offset = 0; offset != left.size(); offset += pixel_size)
                    different += std::memcmp(left.data() + offset, right.data() + offset, pixel_size) != 0;
                Require(different == 0, "scene " + std::to_string(scene) + ": " +
                    std::to_string(different) + " pixels of " + source + " are different");
            }
        }
        device.publish_graph();
    }
    Log.write("near leaves: " + std::to_string(leaf_pixels) + " pixels, near solids: " +
        std::to_string(solid_pixels) + " pixels");
    Require(leaf_pixels > 200'000 && solid_pixels > 200'000, "the scenes have too few near surfaces");
}

// The G-buffer has 12 bytes for each pixel. Small triangles with every kind of normal, sky
// light, material and light of their own must come out of it again.
void GBufferKeepsTheSurface()
{
    ColorDevice device;
    device.set_environment(DaylightScene());
    constexpr std::array<float, 4> Lights = {0.f, 1.f, 16.f, -1.f};
    constexpr int Columns = 16, Rows = 9, Cell = 20;
    std::vector<SampledOpaqueMaterialHandle> materials;
    const TextureHandle color = device.create_solid({.5f, .5f, .5f});
    for (int index = 0; index != 32; ++index)
    {
        R4SurfaceLighting lighting;
        lighting.thm_material = static_cast<float>(index) * .13f;
        lighting.emissive_light = Lights[index % 4];
        materials.push_back(device.core.create_sampled_opaque_material(
            color, {}, R4MaterialRecipe::Opaque, {}, lighting));
    }
    for (int frame = 0; frame != 500 && !device.core.sampled_image_ready(color); ++frame)
        device.render_image();

    std::mt19937 random(5);
    std::array<double, 2> largest = {};
    for (int frame = 0; frame != 20; ++frame)
    {
        device.draws.clear();
        device.triangles.clear();
        std::array<std::uint32_t, Columns * Rows> vertices;
        for (int cell = 0; cell != Columns * Rows; ++cell)
        {
            // Along an axis, where the coordinates are at their ends, or anywhere.
            vertices[cell] = frame == 0 && cell < 6 ?
                (cell % 2 == 0 ? 0x808080u : 0x7f7f7fu) ^ 0x7fu << cell / 2 * 8 : random();
            const float x = (cell % Columns + .5f) / Columns * 2.f - 1.f;
            const float y = (cell / Columns + .5f) / Rows * 2.f - 1.f;
            device.add_draw(materials[cell % 32], .5f, vertices[cell],
                R5GameplayShaderFamily::RigidOpaque, 0U,
                {{{x - .05f, y - .09f}, {x + .05f, y - .09f}, {x, y + .09f}}});
        }
        const std::vector<CapturedImage> images = CaptureFrame(device);
        for (int cell = 0; cell != Columns * Rows; ++cell)
        {
            const std::size_t pixel = (cell / Columns * Cell + Cell / 2) * Image::Width +
                cell % Columns * Cell + Cell / 2;
            const StoredSurface stored = ReadSurface(ImageOf(images, "gameplay_rigid.normal"),
                ImageOf(images, "gameplay_rigid.material"), pixel);
            std::array<double, 3> normal;
            for (int axis = 0; axis != 3; ++axis)
                normal[axis] = (vertices[cell] >> axis * 8 & 255) / 127.5 - 1.;
            const double length = std::hypot(normal[0], normal[1], normal[2]);
            for (const int part : {0, 1})
            {
                const auto& other = part == 0 ? stored.normal : stored.receiver;
                const double sine = std::hypot(normal[1] * other[2] - normal[2] * other[1],
                    normal[2] * other[0] - normal[0] * other[2],
                    normal[0] * other[1] - normal[1] * other[0]) / length;
                const double cosine = (normal[0] * other[0] + normal[1] * other[1] +
                    normal[2] * other[2]) / length;
                largest[part] = std::max(largest[part],
                    std::atan2(sine, cosine) * 180. / std::numbers::pi);
            }
            const int material = static_cast<int>(std::lround(
                r4_material_coordinate(static_cast<float>(cell % 32) * .13f) * 31.f / 1.333333333f));
            Require(stored.hemi == static_cast<int>(vertices[cell] >> 24) &&
                    stored.light == cell % 4 && stored.material == material,
                "triangle " + std::to_string(cell) + " of frame " + std::to_string(frame) +
                    " lost its sky light, own light or material");
        }
    }
    Log.write("largest errors: normal " + std::to_string(largest[0]) + ", without bumps " +
        std::to_string(largest[1]) + " degrees");
    // A driver may cut off what does not fit into 16-bit floats.
    Require(largest[0] < .15 && largest[1] < 1., "the normals are not precise enough");
}

// The terrain does not read a layer that has no weight in the pixels of a thread.
void TerrainLayersWithoutWeightChangeNothing()
{
    ColorDevice device;
    device.set_environment(DaylightScene());
    std::mt19937 random(17);
    // Each mip has a color of its own, so a pixel that takes a wrong one shows it.
    std::vector<TextureHandle> textures;
    const auto layer_texture = [&] {
        constexpr std::uint32_t Size = 64;
        R5PreparedSampledImage image;
        image.width = image.height = Size;
        image.mip_levels = 7;
        image.array_layers = 1;
        for (std::uint32_t mip = 0; mip != image.mip_levels; ++mip)
        {
            const std::uint32_t size = Size >> mip;
            image.subresources.push_back({.mip_level = mip, .width = size, .height = size,
                .data_offset = image.data.size(), .data_size = std::size_t{4} * size * size});
            const std::uint32_t color = random();
            for (std::uint32_t texel = 0; texel != size * size; ++texel)
            {
                for (const int shift : {0, 8, 16, 24})
                    image.data.push_back(static_cast<std::byte>(((color >> shift) & 0xdfU) + random() % 32));
            }
        }
        textures.push_back(device.core.reserve_sampled_image({.format = TextureFormat::Rgba8Unorm,
            .width = Size, .height = Size, .mip_levels = image.mip_levels, .array_layers = 1}));
        Require(device.core.enqueue_sampled_image(textures.back(), std::move(image)),
            "texture upload was not queued");
        return textures.back();
    };
    // One layer, sharp and soft borders, all four, and none.
    R4MaterialTextures terrain;
    terrain.detail_scale = 24.f;
    textures.push_back(device.create_texture({{1.f, 0.f, 0.f, 0.f}, {1.f, 0.f, 0.f, 0.f}, {0.f, 1.f, 0.f, 0.f},
        {0.f, .5f, .5f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {.25f, .25f, .25f, .25f}, {0.f, 0.f, 0.f, 0.f}}));
    terrain.handles[0] = textures.back();
    for (std::size_t layer = 1; layer != 9; ++layer)
        terrain.handles[layer] = layer_texture();
    textures.push_back(device.create_solid({.4f, .5f, .3f}));
    const auto material = device.core.create_sampled_opaque_material(
        textures.back(), {}, R4MaterialRecipe::Terrain, terrain);
    // A ground that reaches from the feet far away.
    device.add_draw(material, 1.f, PackedTowardCamera, R5GameplayShaderFamily::Terrain, R5GameplayDrawNear);
    auto& corners = device.triangles.back();
    for (std::size_t corner = 0; corner != corners.size(); ++corner)
    {
        const std::array<float, 2> place = std::array<std::array<float, 2>, 3>{
            {{-60.f, .3f}, {0.f, 60.f}, {60.f, .3f}}}[corner % 3];
        corners[corner].position = {place[0], -.8f + place[1] * .05f, place[1]};
        corners[corner].uv0 = {place[0] * .05f, place[1] * .05f};
    }
    for (int frame = 0; !std::ranges::all_of(textures, [&](TextureHandle texture) {
             return device.core.sampled_image_ready(texture); }); ++frame)
    {
        Require(frame != 500, "the textures did not arrive");
        device.render_image();
    }
    device.publish_graph();
    const std::vector<CapturedImage> shipped = CaptureFrame(device);
    device.publish_graph(Shaders::WithAllLayers);
    const std::vector<CapturedImage> all = CaptureFrame(device);
    for (const CapturedImage& image : shipped)
    {
        if (!image.source.starts_with("gameplay_rigid."))
            continue;
        const auto& expected = ImageOf(all, image.source).bytes;
        std::size_t different = 0;
        for (std::size_t index = 0; index != expected.size(); ++index)
            different += expected[index] != image.bytes[index];
        Require(different == 0, std::to_string(different) + " bytes of " + image.source + " are different");
    }
    const auto& albedo = ImageOf(shipped, "gameplay_rigid.albedo").bytes;
    std::set<std::array<std::byte, 3>> colors;
    for (std::size_t pixel = 0; pixel + 4 <= albedo.size(); pixel += 4)
        colors.insert({albedo[pixel], albedo[pixel + 1], albedo[pixel + 2]});
    Log.write("terrain: " + std::to_string(colors.size()) + " colors");
    Require(colors.size() > 100, "the picture shows no terrain");
}

// The frame draws only the parts of the sun's shadow maps that a pixel reads. The CPU looks
// here at every pixel of random scenes, with the hands and the sun shafts.
void SunMapsHoldWhatTheFrameReads()
{
    ColorDevice device;
    constexpr int Width = 480;
    constexpr int Height = 270;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    const auto material = device.core.create_sampled_opaque_material(device.create_solid({.5f, .5f, .5f}));
    std::mt19937 random(5);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    const auto unproject = [](const std::array<float, 16>& matrix, double x, double y, double depth) {
        std::array<double, 3> result;
        const auto row = [&](int index) {
            return matrix[index * 4] * x + matrix[index * 4 + 1] * y +
                matrix[index * 4 + 2] * (1. - depth) + matrix[index * 4 + 3];
        };
        for (int axis = 0; axis != 3; ++axis)
            result[axis] = row(axis) / row(3);
        return result;
    };
    std::array<int, 3> drawn = {}, skipped = {};
    int closed_rooms = 0;
    double smallest_share = 1.;
    std::size_t spared = 0;
    for (int scene_index = 0; scene_index != 40; ++scene_index)
    {
        const std::string name = "scene " + std::to_string(scene_index);
        const bool shafts = scene_index % 4 == 1, room = scene_index % 5 == 2, sky = scene_index % 3 != 0;
        r4::Scene scene = DaylightScene();
        const r4::Color sun = r4::normalize({between(-1.f, 1.f), between(-1.f, -.05f), between(-1.f, 1.f)});
        std::ranges::copy(sun, scene.sun_direction.begin());
        device.set_environment(scene);
        look_along_z(device.frame, 1.17f, .66f);
        device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
        device.frame.sun_shafts = {shafts ? .5f : 0.f, 15.f, 0.f, 0.f};
        const auto quality = r5_sun_quality(static_cast<R5SunQuality>(scene_index % 5), 2048);
        device.sun_shadow = SunShadow(scene, .66f, quality);
        device.draws.clear();
        device.triangles.clear();
        const auto add = [&](std::array<float, 3> center, float size, float hemi, std::uint32_t flags = 0) {
            device.add_draw(material, 1.f, 0x0080ff80u | std::to_integer<std::uint32_t>(Unorm(hemi)) << 24,
                R5GameplayShaderFamily::RigidOpaque, flags);
            for (auto& vertex : device.triangles.back())
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    vertex.position[axis] = center[axis] + between(-size, size);
                vertex.position[2] = std::max(vertex.position[2], .3f);
            }
        };
        // Things at some distances only, so that some maps are not read.
        const float nearest = std::array{1.f, 25.f, 50.f, 1.f}[scene_index / 5 % 4];
        const float farthest = nearest * std::array{4.f, 1.4f, 1.6f, 80.f}[scene_index / 5 % 4];
        const auto hemi = [&] { return room ? between(0.f, 2.f / 255.f) : between(.1f, 1.f); };
        for (int thing = 0; thing != 30; ++thing)
        {
            const float z = nearest * std::pow(farthest / nearest, between(0.f, 1.f));
            add({between(-.8f, .8f) * z, between(-.45f, .45f) * z, z}, z * between(.02f, .1f), hemi());
        }
        if (!sky)
        {
            add({0.f, 0.f, farthest * 1.15f}, .01f, hemi());
            device.triangles.back()[0].position = {-9.f * farthest, -9.f * farthest, farthest * 1.15f};
            device.triangles.back()[1].position = {9.f * farthest, -9.f * farthest, farthest * 1.15f};
            device.triangles.back()[2].position = {0.f, 20.f * farthest, farthest * 1.15f};
        }
        if (scene_index % 2 == 0)
            add({between(-.2f, .2f), between(-.2f, .2f), .6f}, .1f, hemi(),
                static_cast<std::uint32_t>(RenderDomain::Hud));
        // Casters up to 900 m toward the sun, most of which shadow nothing in view. Half of them sway.
        device.frame.wind_direction_and_strength = {between(-.2f, .2f), 0.f, between(-.2f, .2f), 1.f};
        device.frame.vegetation_wave = {between(.1f, 2.f), between(.1f, 2.f), between(.1f, 2.f), between(0.f, 9.f)};
        for (int caster = 0; caster != 60; ++caster)
        {
            const float z = nearest * std::pow(farthest / nearest, between(-.5f, 1.2f));
            const float away = std::pow(900.f, between(0.f, 1.f));
            const float size = between(.02f, .2f) * z + .2f;
            const std::array<float, 3> center = {between(-1.5f, 1.5f) * z - sun[0] * away,
                between(-1.f, 1.f) * z - sun[1] * away, z - sun[2] * away};
            device.add_draw(material, 1.f, PackedTowardCamera, caster % 2 == 0 ?
                    R5GameplayShaderFamily::Tree : R5GameplayShaderFamily::RigidOpaque, R5GameplayDrawShadowOnly);
            float sway = 0.f;
            for (auto& vertex : device.triangles.back())
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    vertex.position[axis] = center[axis] + between(-size, size);
                vertex.vegetation_rigidity = between(0.f, 3.f);
                sway = std::max(sway, std::abs(vertex.position[1] * vertex.vegetation_rigidity));
            }
            device.draws.back().bounding_sphere = {center[0], center[1], center[2], size * 1.7321f};
            if (caster % 2 == 0)
            {
                r5_add_room_for_wind(device.draws.back(), sway, device.frame.wind_direction_and_strength[0],
                    device.frame.wind_direction_and_strength[2]);
            }
        }

        // Both start with a new graph, which has not seen a frame.
        device.publish_graph();
        const std::vector<CapturedImage> images = CaptureFrame(device);
        device.publish_graph(Shaders::WithoutSunBounds);
        const std::vector<CapturedImage> whole_maps = CaptureFrame(device);
        const auto& left = ImageOf(images, "gameplay_lighting.sceneColor").bytes;
        const auto& right = ImageOf(whole_maps, "gameplay_lighting.sceneColor").bytes;
        const std::size_t pixel_size = left.size() / (std::size_t{Width} * Height);
        int different = 0;
        for (std::size_t offset = 0; offset != left.size(); offset += pixel_size)
            different += std::memcmp(left.data() + offset, right.data() + offset, pixel_size) != 0;
        Require(different == 0, name + ": " + std::to_string(different) +
            " pixels are different with the whole maps of the sun");
        R5GpuSunViews views;
        std::memcpy(&views, ImageOf(images, R5CapturedSunViews).bytes.data(), sizeof(views));
        const CapturedImage& depths = ImageOf(images, "gameplay_near_solid_depth.depth");
        const bool closed = room && !sky;
        closed_rooms += closed;
        Require((views[0].sees_sky == 0) == closed, name + ": a closed room is not told from an open place");
        std::array<int, 3> readers = {};
        for (std::size_t pixel = 0; pixel != std::size_t{Width} * Height; ++pixel)
        {
            float depth;
            std::memcpy(&depth, depths.bytes.data() + pixel * 4, sizeof(depth));
            if (depth >= 1.f)
                continue;
            const double x = (static_cast<double>(pixel % Width) + .5) / Width * 2. - 1.;
            const double y = (static_cast<double>(pixel / Width) + .5) / Height * 2. - 1.;
            // Both projections of this test are the same, so the hands need no other matrix.
            const auto position = unproject(device.frame.inverse_view_projection, x, y,
                depth < .02f ? depth / .02 : depth);
            const double distance = std::sqrt(position[0] * position[0] + position[1] * position[1] +
                position[2] * position[2]);
            const auto& shadow = device.sun_shadow;
            // r5_sun_map_share of sun_maps.hlsl.
            double rest = distance <= shadow.split_distances[2] ? 1. : 0.;
            for (std::size_t map = 0; map != 3; ++map)
            {
                double border = .98;
                for (std::size_t row = 0; map != 2 && row != 2; ++row)
                {
                    const float* values = shadow.view_projection[map].data() + row * 4;
                    border = std::min(border, .98 - std::abs(values[0] * position[0] +
                        values[1] * position[1] + values[2] * position[2] + values[3]));
                }
                const double share = map == 2 ? 1. : std::clamp(std::min(border / .1,
                    (shadow.split_distances[map] - distance) / shadow.transition_widths[map]), 0., 1.);
                const bool surface = rest * share > 0.;
                rest *= 1. - share;
                const bool shaft = shafts && map == 2;
                readers[map] += surface || shaft;
                if (closed)
                    continue;
                // The reads around a surface, and those of the shafts on the way to it.
                const double texel = shadow.normal_offsets[map] / 2.1213 * shadow.inverse_extents[map];
                const double reach = shadow.settings[2] > 1 ? texel * (1. + std::max(1., std::ceil(
                    5. / 2048. * std::array{20., 40., 160.}[map] * shadow.inverse_extents[map] / texel - .51))) :
                    1.5 * texel;
                const auto check = [&](double part, double around) {
                    const auto& matrix = shadow.view_projection[map];
                    std::array<double, 3> clip;
                    for (std::size_t row = 0; row != 3; ++row)
                    {
                        clip[row] = matrix[row * 4 + 3];
                        for (std::size_t axis = 0; axis != 3; ++axis)
                            clip[row] += matrix[row * 4 + axis] * position[axis] * part;
                    }
                    const auto& limits = views[map].limits;
                    for (std::size_t axis = 0; axis != 2; ++axis)
                    {
                        const double low = std::max(clip[axis] - 2. * around, -1.);
                        const double high = std::min(clip[axis] + 2. * around, 1.);
                        Require(low >= limits[axis] / R5SunViewScale - 1e-6 &&
                                high <= -limits[axis + 2] / R5SunViewScale + 1e-6,
                            name + ": pixel " + std::to_string(pixel) + " reads outside map " + std::to_string(map));
                    }
                    Require(clip[2] <= -limits[4] / R5SunViewScale + 1e-6,
                        name + ": a surface is deeper than map " + std::to_string(map) + " says");
                };
                if (surface)
                    check(1., reach);
                for (int step = 1; shaft && step != 5; ++step)
                    check(step * .25, texel);
            }
        }
        for (std::size_t map = 0; map != 3; ++map)
        {
            const auto& limits = views[map].limits;
            const double width = -static_cast<double>(limits[0]) - limits[2];
            const double height = -static_cast<double>(limits[1]) - limits[3];
            const bool needed = !closed && width >= 0. && height >= 0.;
            Require(needed || closed || readers[map] == 0, name + ": map " + std::to_string(map) + " is missing");
            // Rounding at the ends of the maps can add a few readers, but not from far away.
            Require(!needed || readers[map] != 0 || nearest > 5.f || farthest > 15.f,
                name + ": map " + std::to_string(map) + " is drawn for nothing");
            drawn[map] += needed;
            skipped[map] += !needed;
            if (needed)
                smallest_share = std::min(smallest_share, width * height / 4. / R5SunViewScale / R5SunViewScale);
            // Without draws the map keeps its clear value.
            const CapturedImage& image = ImageOf(images, "gameplay_sun_shadow_opaque" + std::to_string(map) + ".depth");
            std::vector<float> texels(image.bytes.size() / sizeof(float));
            std::memcpy(texels.data(), image.bytes.data(), image.bytes.size());
            Require(needed || std::ranges::all_of(texels, [](float texel) { return texel == 1.f; }),
                name + ": map " + std::to_string(map) + " was drawn");
            const std::vector<std::byte>& whole = ImageOf(whole_maps, image.source).bytes;
            const auto side = static_cast<std::size_t>(std::lround(std::sqrt(texels.size())));
            for (std::size_t texel = 0; needed && texel != texels.size(); ++texel)
            {
                const double x = (static_cast<double>(texel % side) + .5) / side * 2. - 1.;
                const double y = (static_cast<double>(texel / side) + .5) / side * 2. - 1.;
                const bool inside = x >= limits[0] / R5SunViewScale && x <= -limits[2] / R5SunViewScale &&
                    y >= limits[1] / R5SunViewScale && y <= -limits[3] / R5SunViewScale;
                float full;
                std::memcpy(&full, whole.data() + texel * sizeof(full), sizeof(full));
                spared += full < 1.f && texels[texel] == 1.f;
                // Casters behind all that the frame shows may be missing.
                Require(!inside || texels[texel] == full ||
                        std::min(texels[texel], full) > -limits[4] / R5SunViewScale,
                    name + ": map " + std::to_string(map) + " lacks a caster");
            }
        }
    }
    Log.write("sun maps: " + std::to_string(drawn[0]) + " " + std::to_string(drawn[1]) + " " +
        std::to_string(drawn[2]) + " drawn, " + std::to_string(skipped[0]) + " " + std::to_string(skipped[1]) +
        " " + std::to_string(skipped[2]) + " not, smallest part " + std::to_string(smallest_share) +
        ", " + std::to_string(spared) + " texels spared");
    // A room under a roof looks the same without its maps, also with sun shafts. Then the
    // back wall sees a little of the sky, and the maps come back in the same frame.
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {.3f, -.8f, .52f};
    device.set_environment(scene);
    look_along_z(device.frame, 1.17f, .66f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    device.frame.sun_shafts = {.5f, 15.f, 0.f, 0.f};
    device.sun_shadow = SunShadow(scene);
    device.draws.clear();
    device.triangles.clear();
    const auto add = [&](const std::array<std::array<float, 3>, 3>& corners, float hemi) {
        device.add_draw(material, 1.f, ColorDevice::normal_hemi(hemi), R5GameplayShaderFamily::RigidOpaque);
        for (std::size_t corner = 0; corner != 3; ++corner)
            device.triangles.back()[corner].position = corners[corner];
    };
    // A roof with some thickness, because the offset of a receiver would leave a thin one.
    for (const float height : {2.f, 6.f})
        add({{{-300.f, height, -300.f}, {300.f, height, -300.f}, {0.f, height, 600.f}}}, 0.f);
    add({{{-300.f, -2.f, -300.f}, {300.f, -2.f, -300.f}, {0.f, -2.f, 600.f}}}, 1.f / 255.f);
    // Or the engine has found that the sun reaches a wall.
    for (const auto& [hemi, found] : {std::pair{2.f / 255.f, false}, {4.f / 255.f, false}, {0.f, true}})
    {
        device.frame.sun_direction[3] = found ? 1.f : 0.f;
        add({{{-300.f, -300.f, 30.f}, {300.f, -300.f, 30.f}, {0.f, 600.f, 30.f}}}, hemi);
        device.publish_graph();
        const std::vector<CapturedImage> images = CaptureFrame(device);
        R5GpuSunViews views;
        std::memcpy(&views, ImageOf(images, R5CapturedSunViews).bytes.data(), sizeof(views));
        Require((views[0].sees_sky != 0) == (hemi > .01f || found), "the maps of the room do not follow its light");
        device.publish_graph(Shaders::WithoutClosedRooms);
        const std::vector<CapturedImage> all_maps = CaptureFrame(device);
        Require(ImageOf(images, "gameplay_lighting.sceneColor").bytes ==
                ImageOf(all_maps, "gameplay_lighting.sceneColor").bytes,
            "a room without shadow maps of the sun looks different");
        // Without the casters the sun lights nothing, but the engine hears that it is wanted.
        device.frame.sun_direction[3] = -1.f;
        device.publish_graph();
        const std::vector<CapturedImage> no_casters = CaptureFrame(device);
        std::memcpy(&views, ImageOf(no_casters, R5CapturedSunViews).bytes.data(), sizeof(views));
        Require(views[0].sees_sky == 0 && (views[0].wanted != 0) == (hemi > .01f),
            "a frame without casters of the sun does not say whether it wants them");
        Require(ImageOf(no_casters, "gameplay_lighting.sceneColor").bytes ==
                ImageOf(images, "gameplay_lighting.sceneColor").bytes,
            "the sun shines in a room without its casters");
        // Nor beyond the maps.
        const float end = std::exchange(device.sun_shadow.split_distances[2], 10.f);
        Require(ImageOf(CaptureFrame(device), "gameplay_lighting.sceneColor").bytes ==
                ImageOf(images, "gameplay_lighting.sceneColor").bytes,
            "the sun shines on a far wall without its casters");
        device.sun_shadow.split_distances[2] = end;
        for (int frame = 0; frame != 3; ++frame)
            CaptureFrame(device);
        Require(device.core.sun_wanted() == (hemi > .01f), "the engine does not hear whether the sun is wanted");
        device.draws.pop_back();
    }
    Require(closed_rooms > 1 && std::ranges::min(drawn) > 4 && std::ranges::min(skipped) > 4 && smallest_share < .1 &&
            spared > 500'000,
        "the scenes test too little");
}

// Without its casters the sun is off, and none of its passes runs. Then it must come back as
// it was, also the shafts.
void TheSunGoesAndComesBack()
{
    ColorDevice device;
    constexpr int Width = 480;
    constexpr int Height = 270;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {.3f, -.8f, .52f};
    device.set_environment(scene);
    look_along_z(device.frame, 1.17f, .66f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    device.frame.sun_shafts = {.5f, 15.f, 0.f, 0.f};
    device.sun_shadow = SunShadow(scene);
    const auto material = device.core.create_sampled_opaque_material(device.create_solid(scene.albedo));
    const auto add = [&](const std::array<std::array<float, 3>, 3>& corners) {
        device.add_draw(material, 1.f, ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque);
        for (std::size_t corner = 0; corner != 3; ++corner)
            device.triangles.back()[corner].position = corners[corner];
    };
    add({{{-300.f, -2.f, -300.f}, {300.f, -2.f, -300.f}, {0.f, -2.f, 600.f}}});
    // Its shadow covers a part of the ground.
    add({{{-4.f, 1.f, 6.f}, {4.f, 1.f, 6.f}, {0.f, 1.f, 14.f}}});
    const auto draw = [&](float sun) {
        device.frame.sun_direction[3] = sun;
        return CaptureFrame(device);
    };
    const auto same = [](const std::vector<CapturedImage>& left, const std::vector<CapturedImage>& right) {
        // Copied after the last pass that draws to it, so with the shafts.
        constexpr const char* source = "gameplay_lighting.sceneColor";
        return ImageOf(left, source).bytes == ImageOf(right, source).bytes;
    };
    device.publish_graph();
    for (int frame = 0; frame != 500 && (frame < 4 || device.core.sampled_images_loading()); ++frame)
        device.render_image();
    const std::vector<CapturedImage> on = draw(0.f);
    Require(same(on, draw(0.f)), "the picture changes without a reason");
    std::vector<CapturedImage> off;
    for (int frame = 0; frame != 4; ++frame)
    {
        std::vector<CapturedImage> images = draw(-1.f);
        R5GpuSunViews views;
        std::memcpy(&views, ImageOf(images, R5CapturedSunViews).bytes.data(), sizeof(views));
        Require(views[0].sees_sky == 0 && views[0].wanted == 1, "the search for a pixel in the sun has stopped");
        Require(!same(on, images) && (off.empty() || same(off, images)), "the sun is not off, or not all of it");
        off = std::move(images);
    }
    Require(device.core.sun_wanted(), "the engine does not hear that the sun is wanted");
    for (int frame = 0; frame != 3; ++frame)
        Require(same(on, draw(frame == 1 ? 1.f : 0.f)), "the sun comes back in another way");

    // At night nobody looks for the sun. That is not the same as a cellar.
    device.sun_shadow = {};
    for (int frame = 0; frame != 4; ++frame)
        draw(0.f);
    Require(device.core.sun_wanted(), "a night looks like a cellar");
}

// The first frame of a level still runs the graph of the menu, and a frame can
// fail. Maps that were due in such a frame must be drawn in the next one.
void ShadowMapsOfLostFramesAreDrawnLater()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    device.set_environment(scene);
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    FrameLight lamp;
    lamp.position[0] = .6f;
    lamp.position[2] = -1.f;
    lamp.direction[1] = 0.f;
    lamp.direction[2] = 1.f;
    lamp.range = 4.f;
    lamp.cone = 1.4f;
    AddSpot(device, lamp, 0, device.core.create_sampled_opaque_material(
        device.create_solid({1.f, 1.f, 1.f})).slot);
    const r4::Color dark = r4::surface(scene, pixel.position(scene.depth));
    r4::Scene expected = scene;
    expected.lights.push_back({{lamp.position[0], lamp.position[1], lamp.position[2]},
        lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}});
    const r4::Color lit = r4::surface(expected, pixel.position(scene.depth));

    const auto add_wall = [&] {
        device.add_draw(opaque, .2f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
        device.triangles.back()[0].position = {.06f, -9.f, .2f};
        device.triangles.back()[1].position = {.4f, -9.f, .2f};
        device.triangles.back()[2].position = {.23f, 60.f, .2f};
    };
    device.add_draw(opaque, scene.depth, PackedTowardCamera,
        R5GameplayShaderFamily::RigidOpaque);
    device.expect("map without a wall", pixel, lit);

    R5ShadowMapCache cache;
    const auto decide = [&] {
        cache.begin_frame(device.core.gameplay_frames_drawn());
        const bool redraw = cache.redraw({1, 0, 0, 0, 512}, {}, R5ShadowMapCache::Motion::None);
        device.local_shadows[0].redraw = redraw ? R5ShadowRedrawAll : 0;
        return redraw;
    };
    const auto check_next_frames = [&](const std::string& name, const r4::Color& color) {
        Require(decide(), name + ": the lost map is not drawn");
        Require(device.matches(device.render_pixel(pixel), color),
            name + ": the first frame shows an old map");
        Require(!decide(), name + ": a map that was drawn is drawn again");
        Require(device.matches(device.render_pixel(pixel), color),
            name + ": the map did not stay");
    };

    add_wall();
    device.graph_path = "r5/rendergraphs/bootstrap.json";
    device.publish_graph();
    Require(decide(), "a new map must be drawn");
    device.render_pixel(pixel);
    device.graph_path = GameplayGraph;
    device.publish_graph();
    check_next_frames("frame of the menu graph", dark);

    device.draws.pop_back();
    cache.clear();
    Require(decide(), "a new map must be drawn");
    RequireStatus(device.core.begin_frame(device.window), Status::Success, "frame did not begin");
    Require(device.publish(device.draws), "gameplay scene was rejected");
    RequireStatus(device.core.abort_frame(), Status::Success, "frame did not abort");
    RequireStatus(device.core.end_frame(), Status::Success, "aborted frame did not end");
    check_next_frames("aborted frame", lit);
}

void PointLightsCastShadowsToAllSides()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    // Close to the ground, so that the row of pixels crosses three faces.
    FrameLight lamp;
    lamp.type = FrameLightType::Point;
    lamp.position[1] = .1f;
    lamp.position[2] = .1f;
    lamp.range = 3.f;
    lamp.color[1] = .7f;
    lamp.color[2] = .4f;
    const auto check = [&](const std::string& name, bool wall) {
        device.set_environment(scene);
        device.local_shadows.clear();
        device.draws.clear();
        device.add_draw(opaque, scene.depth, PackedTowardCamera,
            R5GameplayShaderFamily::RigidOpaque);
        if (wall)
        {
            // Halfway to the ground: covers the rays to x = .7 ... 1.1.
            device.add_draw(opaque, .3f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
            device.triangles.back()[0].position = {.35f, -9.f, .3f};
            device.triangles.back()[1].position = {.55f, -9.f, .3f};
            device.triangles.back()[2].position = {.45f, 60.f, .3f};
        }
        AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), 0);
        for (const std::uint32_t x : {8u, 60u, 94u, 98u, 130u, 160u, 190u, 222u, 226u, 300u})
        {
            const Pixel pixel = {x, 60};
            r4::Scene expected = scene;
            if (!wall || x != 300)
            {
                expected.lights = {{{lamp.position[0], lamp.position[1], lamp.position[2]},
                    lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}}};
            }
            // The wall hides the ground behind it from the camera.
            if (!wall || x < 190 || x == 300)
            {
                device.expect(name + " at " + std::to_string(x), pixel,
                    r4::surface(expected, pixel.position(scene.depth)));
            }
        }
    };
    check("point light", false);
    check("point light behind a wall", true);

    // A face without a map lights as if nothing were in the way.
    device.set_environment(scene);
    device.local_shadows[0].axis_and_texel[3] = 0.f;
    device.lights.clear();
    r4::Scene open = scene;
    const Pixel pixel = {300, 60};
    open.lights = {{{lamp.position[0], lamp.position[1], lamp.position[2]},
        lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}}};
    R5GpuLightRecord record;
    record.position_and_range = {
        lamp.position[0], lamp.position[1], lamp.position[2], lamp.range};
    record.color_and_specular = {lamp.color[0], lamp.color[1], lamp.color[2],
        r4::specular_strength(open.lights[0].color)};
    record.type = static_cast<std::uint32_t>(FrameLightType::Point);
    record.projection_index = 0;
    device.lights.push_back(record);
    device.frame.renderer_settings0[0] = 1;
    device.expect("face without a map", pixel, r4::surface(open, pixel.position(scene.depth)));
}

// The map of a lamp in a cellar waits while the ground hides all that the lamp lights.
// The first frame that sees the cellar draws it.
void HiddenLampsDrawNoMaps()
{
    for (const bool spot : {false, true})
    {
        // With more than 16 lights each tile of the screen has its own list.
        for (const bool tiles : {false, true})
        {
            ColorDevice device;
            const Pixel pixel = {300, 60};
            r4::Scene scene = DaylightScene();
            scene.normal = TowardCamera;
            scene.sun_color = {};
            scene.hemi = 1.f;
            device.set_environment(scene);
            const auto opaque = device.core.create_sampled_opaque_material(
                device.create_solid(scene.albedo));
            FrameLight lamp;
            lamp.type = FrameLightType::Point;
            lamp.position[1] = .1f;
            lamp.position[2] = .1f;
            lamp.range = 3.f;
            lamp.color[1] = .7f;
            lamp.color[2] = .4f;
            if (spot)
            {
                lamp.direction[0] = 1.f;
                lamp.direction[1] = 0.f;
                lamp.direction[2] = 0.f;
                lamp.cone = 2.f;
                const std::uint32_t projected = device.core.create_sampled_opaque_material(
                    device.create_solid({1.f, 1.f, 1.f})).slot;
                AddSpot(device, lamp, 0, projected);
            }
            else
                AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), 0);
            for (int index = 0; tiles && index != 20; ++index)
            {
                R5GpuLightRecord& far_light = device.lights.emplace_back();
                far_light.position_and_range = {50.f, 0.f, 0.f, 1.f};
                far_light.color_and_specular = {1.f, 1.f, 1.f, 1.f};
                far_light.type = static_cast<std::uint32_t>(FrameLightType::Point);
            }
            device.frame.renderer_settings0[0] =
                static_cast<std::uint32_t>(device.lights.size());
            const std::string name = std::string(spot ? "spot" : "point light") +
                (tiles ? " among many lights" : "");
            const auto redraw = [&](std::uint32_t value) {
                for (R5GpuLocalShadowRecord& shadow : device.local_shadows)
                    shadow.redraw = value;
            };
            const auto add_wall = [&] {
                device.add_draw(opaque, .3f, PackedTowardCamera,
                    R5GameplayShaderFamily::RigidOpaque);
                device.triangles.back()[0].position = {.35f, -9.f, .3f};
                device.triangles.back()[1].position = {.55f, -9.f, .3f};
                device.triangles.back()[2].position = {.45f, 60.f, .3f};
            };
            const r4::Color dark = r4::surface(scene, pixel.position(scene.depth));
            r4::Scene expected = scene;
            expected.lights.push_back({{lamp.position[0], lamp.position[1], lamp.position[2]},
                lamp.range, {lamp.color[0], lamp.color[1], lamp.color[2]}});
            const r4::Color lit = r4::surface(expected, pixel.position(scene.depth));
            const r4::Color ground = r4::surface(scene, pixel.position(.05f));
            const auto frame = [&](const std::string& step, const r4::Color& color) {
                const std::array<int, 3> actual = device.render_pixel(pixel);
                Require(device.matches(actual, color), name + ": " + step + ": R4 writes " +
                    device.describe(color) + ", R5 wrote " + std::to_string(actual[0]) + " " +
                    std::to_string(actual[1]) + " " + std::to_string(actual[2]));
            };

            device.add_draw(opaque, scene.depth, PackedTowardCamera,
                R5GameplayShaderFamily::RigidOpaque);
            device.expect(name + " in an open cellar", pixel, lit);
            // Nothing but the camera is on the sixth side of the lamp.
            const int seen = DrawnShadowMaps(device);
            Require(seen == (spot ? 1 : 5),
                name + ": an open cellar draws " + std::to_string(seen) + " maps");
            device.add_draw(opaque, .05f, PackedTowardCamera,
                R5GameplayShaderFamily::RigidOpaque, R5GameplayDrawCameraOnly);
            frame("ground above the cellar", ground);
            Require(DrawnShadowMaps(device) == 0, name + ": a hidden lamp draws maps");
            redraw(0);
            frame("ground above the cellar, one frame later", ground);
            // Only a map of the next frame shows the wall.
            device.draws.pop_back();
            add_wall();
            frame("first look into the cellar", dark);
            device.draws.pop_back();
            frame("the map stays", dark);
            redraw(1);
            frame("the wall is gone", lit);

            add_wall();
            frame("the wall is back", dark);
            device.draws.pop_back();
            // The ground has a hole of one pixel, which is not one of those that the first
            // search looks at. This is all that the lamp lights in the picture.
            const float x = pixel.position(0.f)[0];
            const float y = pixel.position(0.f)[1];
            const float right = 1.f / 320.f;
            const float down = 1.f / 180.f;
            for (const std::array<std::array<float, 2>, 3>& side :
                {std::array<std::array<float, 2>, 3>{{{x - right, -99.f}, {x - right, 99.f}, {-99.f, 0.f}}},
                    {{{x + right, -99.f}, {x + right, 99.f}, {99.f, 0.f}}},
                    {{{-99.f, y - down}, {99.f, y - down}, {0.f, -99.f}}},
                    {{{-99.f, y + down}, {99.f, y + down}, {0.f, 99.f}}}})
            {
                device.add_draw(opaque, .05f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
                    R5GameplayDrawCameraOnly, side);
            }
            const Image image = device.render_colors();
            const auto shows = [&](int column, int row, const r4::Color& color) {
                const auto& actual = image.at(column, row);
                return device.matches({static_cast<int>(std::lround(actual[0] * 255.f)),
                    static_cast<int>(std::lround(actual[1] * 255.f)),
                    static_cast<int>(std::lround(actual[2] * 255.f))}, color);
            };
            Require(shows(300, 60, lit), name + ": the map of a single pixel is missing");
            Require(shows(299, 60, ground) && shows(301, 60, ground) && shows(300, 59, ground) &&
                    shows(300, 61, ground), name + ": the hole is wider than one pixel");
            Require(DrawnShadowMaps(device) == 1, name + ": one pixel draws more than one map");
        }
    }
}

// depth_of_field.ps with the blur of pp_blur.ps, but with the filtering of R5: each tap
// of the first pass is the mean of four pixels, and the result has no blocks.
void DepthOfFieldMatchesR4()
{
    Device device;
    constexpr double Sky = 30;
    std::array<float, 4> distances = {};
    device.frame_setup = [&](R5GpuFrameData& frame) {
        look_along_z(frame, 1, 1, .005);
        frame.environment_ambient = {.5f, .5f, .5f, 1};
        frame.depth_of_field = distances;
    };
    const std::vector<std::uint32_t> materials = device.create_color_materials(
        {{250, 40, 40, 255}, {40, 250, 40, 255}, {40, 40, 250, 255}, {240, 240, 240, 255}});
    // Columns of 7 pixels at different distances. The first one is a weapon in the
    // hands, and nothing covers the last ones.
    constexpr std::array<double, 5> Depths = {.4, 2, 5, 14, 60};
    constexpr int Width = 7, Columns = 38;
    const auto column_depth = [&](int x) {
        return x / Width < Columns ? Depths[x / Width % Depths.size()] : Sky;
    };
    std::vector<Quad> quads;
    quads.reserve(Columns);
    std::vector<R5GameplayDrawInput> draws;
    for (int column = 0; column != Columns; ++column)
    {
        quads.push_back(quad(column * Width / 160. - 1, -1, (column + 1) * Width / 160. - 1, 1,
            column_depth(column * Width), PackedTowardCamera, 0));
        draws.push_back(opaque(quads.back(), materials[column % materials.size()]));
        if (column % Depths.size() == 0)
        {
            draws.back().flags = static_cast<std::uint32_t>(RenderDomain::Hud);
            draws.back().family = R5GameplayShaderFamily::Hud;
        }
    }
    for (int frame = 0; frame != 8; ++frame)
        device.render(draws);
    const ScreenshotImage dry = device.capture(draws);

    using Picture = std::vector<Color>;
    const auto weight = [](int tap) { return std::exp(-.5 * tap * tap / (2.5 * 2.5)); };
    constexpr int HalfWidth = 160, HalfHeight = 90;
    Picture across(HalfWidth * HalfHeight), blur(HalfWidth * HalfHeight);
    const auto filter = [&](Picture& picture, const auto& read) {
        for (int y = 0; y != HalfHeight; ++y)
        {
            for (int x = 0; x != HalfWidth; ++x)
            {
                double total = 0;
                Color sum = {};
                for (int tap = -3; tap <= 3; ++tap)
                {
                    const Color color = read(x, y, tap);
                    total += weight(tap);
                    for (std::size_t channel = 0; channel != 3; ++channel)
                        sum[channel] += weight(tap) * color[channel];
                }
                for (double& channel : sum)
                    channel /= total;
                picture[y * HalfWidth + x] = sum;
            }
        }
    };
    filter(across, [&](int x, int y, int tap) {
        // Beyond the edge only the last pixel counts.
        const double place = std::clamp(2. * (x + tap) + 1, .5, 319.5) - .5;
        const auto left = static_cast<std::uint32_t>(place);
        const double share = place - left;
        Color mean = {};
        for (const std::uint32_t row : {2U * y, 2U * y + 1})
        {
            const Color first = PixelColor(dry, left, row);
            const Color second = PixelColor(dry, std::min(left + 1, 319U), row);
            for (std::size_t channel = 0; channel != 3; ++channel)
                mean[channel] += std::lerp(first[channel], second[channel], share) / 2;
        }
        return mean;
    });
    filter(blur, [&](int x, int y, int tap) {
        return across[std::clamp(y + tap, 0, HalfHeight - 1) * HalfWidth + x];
    });

    for (const auto& [name, near_blur, focus, far_blur] :
        {std::tuple{"usual", -1.f, 0.f, 800.f}, {"reload", 0.f, .5f, 5.f},
            {"aim", 6.f - 1500.f, 6.f, 16.f}, {"near", 1.f, 3.f, 100.f}})
    {
        distances = r4_depth_of_field(near_blur, focus, far_blur, static_cast<float>(Sky));
        const ScreenshotImage image = device.capture(draws);
        int blurred = 0;
        for (std::uint32_t y = 1; y < 180; y += 59)
        {
            for (std::uint32_t x = 0; x != 320; ++x)
            {
                const double distance = column_depth(static_cast<int>(x)) - focus;
                double amount = std::clamp(distance / (far_blur - focus), 0., 1.) +
                    std::clamp(distance / (near_blur - focus), 0., 1.);
                amount *= 12 * amount;
                amount /= 1 + amount;
                blurred += amount > .5;
                const double place = std::min((x + .5) / 2, HalfWidth - .5) - .5;
                const double low = std::floor(place);
                // All rows are equal.
                const Color first = blur[HalfWidth + std::max(static_cast<int>(low), 0)];
                const Color second =
                    blur[HalfWidth + std::min(static_cast<int>(low) + 1, HalfWidth - 1)];
                Color expected = PixelColor(dry, x, y);
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    expected[channel] = std::lerp(expected[channel],
                        std::lerp(first[channel], second[channel], place - low), amount);
                }
                RequirePixel(image, x, y, expected, std::string("depth of field, ") + name);
            }
        }
        Require((blurred > 100) == (std::string_view(name) != "usual"),
            std::string("wrong amount of blur: ") + name + ", " + std::to_string(blurred));
    }
    distances = {};
    Require(device.capture(draws).pixels == dry.pixels, "depth of field does not switch off");
    Require(!device.core.fatal_failed(), "depth of field was fatal");
}

// R4 lights the hands where the projection of the world would show their depth, and
// only if the volume of the light holds what the depth buffer says about them.
void LightsReachTheHandsLikeR4()
{
    constexpr float FarPlane = 100, WorldNear = .2f, HandNear = .005f, Hand = .45f, Wall = 6;
    // Of half the view.
    constexpr std::array<float, 2> WorldTangent = {1.6f, .9f}, HandTangent = {.5f, .28f};
    // On the ray of a pixel, at a distance along the view.
    const auto place = [&](const Pixel& pixel, float depth) {
        const r4::Color clip = pixel.position(0);
        return r4::Color{clip[0] * WorldTangent[0] * depth, clip[1] * WorldTangent[1] * depth, depth};
    };
    // What the first 2% of the depth range mean in the projection of the world.
    const float stored = .02f * FarPlane / (FarPlane - HandNear) * (1 - HandNear / Hand);
    const float volume_depth = WorldNear * FarPlane / (FarPlane - stored * (FarPlane - WorldNear));

    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_color = {};
    scene.hemi = 1.f;
    const auto material = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    constexpr std::array<float, 4> Beam = {.8f, .7f, .6f, .5f};
    const std::uint32_t beam = device.core.create_sampled_opaque_material(
        device.create_solid({Beam[0], Beam[1], Beam[2]}, false, Beam[3])).slot;

    const auto check = [&](const std::string& name, FrameLight light, const r4::Color& position,
                           const Pixel& pixel, bool reaches_hand, bool tilted = false) {
        std::ranges::copy(position, light.position);
        std::ranges::copy(r4::Color{1.f, .9f, .7f}, light.color);
        const bool spot = light.type == FrameLightType::Spot;
        const auto expected = [&](const r4::Color& where, bool lit, bool side) {
            r4::Scene result = scene;
            if (side)
                result.normal = r4::normalize({38 / 127.5f - 1, 128 / 127.5f - 1, 38 / 127.5f - 1});
            if (lit)
            {
                result.lights.push_back({position, light.range, {1.f, .9f, .7f},
                    spot ? Beam : std::array{1.f, 1.f, 1.f, 1.f}});
            }
            return r4::surface(result, where);
        };
        const auto holds = [&](const r4::Color& where) {
            const r4::Color ray = {
                where[0] - position[0], where[1] - position[1], where[2] - position[2]};
            const float distance = std::sqrt(r4::dot(ray, ray));
            return spot ? ray[2] >= distance * std::cos(light.cone / 2) && ray[2] <= light.range :
                distance <= light.range;
        };
        const r4::Color lit = place(pixel, Hand);
        Require((holds(place(pixel, volume_depth)) && holds(lit)) == reaches_hand,
            name + ": the scene does not test what it says");
        // The second time the lights go through the tiles.
        for (const int others : {0, 20})
        {
            device.set_environment(scene);
            for (const bool hand : {false, true})
            {
                const auto& tangent = hand ? HandTangent : WorldTangent;
                const float near_plane = hand ? HandNear : WorldNear;
                const float depth = FarPlane / (FarPlane - near_plane);
                const float projection[16] = {1 / tangent[0], 0, 0, 0, 0, 1 / tangent[1], 0, 0,
                    0, 0, depth, 1, 0, 0, -depth * near_plane, 0};
                store_r5_gameplay_matrix(projection, hand ?
                    device.frame.hud_view_projection : device.frame.view_projection);
                Require(store_r5_gameplay_inverse_matrix(projection, hand ?
                        device.frame.inverse_hud_view_projection :
                        device.frame.inverse_view_projection),
                    "no inverse matrix");
            }
            device.local_shadows.clear();
            device.shadow_maps = 0;
            device.draws.clear();
            device.triangles.clear();
            // The hands cover the upper half of the view.
            device.add_draw(material, Wall, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
                0, {{{-40, -40}, {80, -40}, {-40, 80}}});
            device.add_draw(material, Hand, tilted ? 0xff268026u : PackedTowardCamera,
                R5GameplayShaderFamily::Hud, 1,
                {{{-9, 0}, {9, 0}, {0, -9}}});
            for (int index = 0; index != others; ++index)
            {
                FrameLight dark;
                dark.type = FrameLightType::Point;
                dark.position[2] = -50;
                dark.range = 1;
                AddShadowedLight(device, dark, {}, 0);
                device.lights.back().projection_index = R5GameplayInvalidIndex;
            }
            if (spot)
                AddSpot(device, light, 0, beam);
            else if (light.shadow)
                AddShadowedLight(device, light, r4_point_shadow_faces(light), 0);
            else
            {
                AddShadowedLight(device, light, {}, 0);
                device.lights.back().projection_index = R5GameplayInvalidIndex;
            }
            const std::string many = others != 0 ? " among many" : "";
            device.expect("hand, " + name + many, pixel, expected(lit, reaches_hand, tilted));
            const Pixel below = {pixel.x, 130};
            const r4::Color wall = place(below, Wall);
            device.expect("wall, " + name + many, below, expected(wall, holds(wall), false));
        }
    };

    FrameLight lamp;
    lamp.type = FrameLightType::Point;
    lamp.shadow = false;
    lamp.direction[1] = 0;
    lamp.direction[2] = 1;
    // Lights of the world, such as those of others who stand close. The one that the
    // flashlight has around it lights nothing; see r4_marks_no_pixel.
    const r4::Color close = {-.5f, -.2f, .4f};
    const Pixel beside_lamp = {60, 60};
    lamp.range = .3f;
    check("small lamp beside the hand", lamp, close, beside_lamp, false);
    lamp.range = 1.5f;
    check("large lamp beside the hand", lamp, close, beside_lamp, true);
    // The left side of the hand, which looks away from the lamp in front of it.
    check("side of the hand behind a lamp", lamp, {-.5f, -.2f, .5f}, {24, 60}, true, true);
    lamp.range = 8;
    check("muzzle flash", lamp, {.1f, -.05f, .3f}, {190, 60}, true);
    lamp.shadow = true;
    check("fire", lamp, {1.2f, .3f, -1.f}, {120, 60}, true);
    // Seen from this lamp, the hand is in another shadow map than where it is drawn.
    lamp.range = 3;
    check("lamp in front of the hand", lamp, {0.f, 0.f, -.1f}, {6, 80}, true);

    lamp.type = FrameLightType::Spot;
    lamp.range = 9;
    lamp.cone = 1;
    check("head torch", lamp, {0.f, .05f, -.4f}, {165, 80}, true);
    check("edge of the head torch", lamp, {.3f, 0.f, -.1f}, {220, 86}, false);
    check("beam that starts beside the hand", lamp, close, {70, 60}, false);
    Require(!device.core.fatal_failed(), "light on the hands was fatal");
}

// The search for the lights of a tile must not lose any of them.
void LightTilesKeepTheImage()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    scene.hemi_color = {.02f, .02f, .02f};
    device.set_environment(scene);
    // Far from the origin, where positions are least precise. The hands have a
    // projection of their own.
    constexpr std::array<double, 3> Camera = {-1199.3, -18.7, 857.4};
    const auto look = [&](double tangent, double near_plane, bool from_camera,
                          auto& matrix, auto& inverse) {
        constexpr double FarPlane = 300;
        const double depth = FarPlane / (FarPlane - near_plane);
        const double x = 9. / 16. / tangent, y = 1. / tangent;
        const std::array<double, 3> eye = from_camera ? std::array<double, 3>{} : Camera;
        const std::array<double, 16> exact = {x, 0, 0, 0, 0, y, 0, 0, 0, 0, depth, 1,
            -eye[0] * x, -eye[1] * y, -depth * near_plane - eye[2] * depth, -eye[2]};
        float projection[16];
        std::ranges::transform(exact, projection, [](double value) { return static_cast<float>(value); });
        store_r5_gameplay_matrix(projection, matrix);
        Require(store_r5_gameplay_inverse_matrix(projection, inverse), "no inverse matrix");
    };
    look(.75, .2, false, device.frame.view_projection, device.frame.inverse_view_projection);
    look(.4, .05, true, device.frame.hud_view_projection, device.frame.inverse_hud_view_projection);
    for (std::size_t axis = 0; axis != 3; ++axis)
        device.frame.camera_position[axis] = static_cast<float>(Camera[axis]);

    std::uint32_t state = 7;
    const auto random = [&](double low, double high) {
        state = state * 1664525u + 1013904223u;
        return low + (high - low) * (state >> 8) / double{1 << 24};
    };
    // A point in front of the camera; nearer ones are as frequent as far ones.
    const auto place = [&](double nearest, double farthest) {
        const double z = nearest * std::pow(farthest / nearest, random(0, 1));
        return std::array<double, 3>{random(-1.3, 1.3) * z, random(-.7, .7) * z, z};
    };
    const auto material = device.core.create_sampled_opaque_material(
        device.create_solid({.8f, .8f, .8f}));
    // Tilted clutter with sky between it, and hands in front.
    for (int index = 0; index != 250; ++index)
    {
        const bool hand = index < 12;
        const std::array<double, 3> center = hand ? place(.15, .7) : place(1, 90);
        device.add_draw(material, 0.f, PackedTowardCamera, hand ?
            R5GameplayShaderFamily::Hud : R5GameplayShaderFamily::RigidOpaque, hand ? 1 : 0);
        for (R5CanonicalVertex& vertex : device.triangles.back())
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                vertex.position[axis] = static_cast<float>(Camera[axis] + center[axis] +
                    random(-.5, .5) * center[2]);
            }
        }
    }
    const std::uint32_t beam = device.core.create_sampled_opaque_material(
        device.create_solid({.8f, .9f, .7f}, false, .5f)).slot;
    for (std::uint32_t index = 0; index != 256; ++index)
    {
        FrameLight light;
        const std::array<double, 3> at = index % 8 == 7 ? place(.1, 1) : place(1, 90);
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            light.position[axis] = static_cast<float>(Camera[axis] + at[axis]);
            light.color[axis] = static_cast<float>(random(.2, 1));
        }
        light.range = static_cast<float>(at[2] * random(.1, .7));
        if (index % 3 == 0)
        {
            const r4::Color direction = r4::normalize({static_cast<float>(random(-1, 1)),
                static_cast<float>(random(-1, 1)), static_cast<float>(random(-1, 1))});
            std::ranges::copy(direction, light.direction);
            light.cone = static_cast<float>(random(.5, 2.4));
            light.range *= 3.f;
            // The first ones cast shadows.
            AddSpot(device, light, index < 48 ? index / 3 : 0, beam);
            if (index >= 48)
                device.local_shadows.back().axis_and_texel[3] = 0.f;
            continue;
        }
        light.type = FrameLightType::Point;
        AddShadowedLight(device, light, {}, 0);
        device.lights.back().projection_index = R5GameplayInvalidIndex;
    }
    device.shadow_maps = 16;

    // The textures arrive during the first frames.
    const auto render = [&] {
        for (int frame = 0; frame != 10; ++frame)
            device.render_colors();
        return device.render_colors();
    };
    const auto differences = [](const Image& left, const Image& right) {
        std::size_t count = 0;
        for (std::size_t index = 0; index != left.pixels.size(); ++index)
            count += left.pixels[index] != right.pixels[index];
        return count;
    };
    for (const std::uint32_t count : {256u, 40u, 17u})
    {
        device.lights.resize(count);
        device.frame.renderer_settings0[0] = count;
        device.publish_graph();
        const Image tiles = render();
        device.publish_graph(Shaders::WithoutLightTiles);
        const std::size_t different = differences(tiles, render());
        Require(different == 0, std::to_string(different) + " pixels lose one of " +
            std::to_string(count) + " lights");
        if (count == 256)
        {
            device.frame.renderer_settings0[0] = 0;
            const std::size_t lit = differences(tiles, render());
            Log.write(std::to_string(lit) + " pixels are lit");
            Require(lit > 20'000, "the lights reach too few pixels");
        }
    }
}

// Solid things and leaves behind others are left out. The picture must stay the same when the camera
// moves, turns and jumps, because the first part of a frame draws what the last one showed.
// A rectangle that faces the camera, seen from both sides. "center" is in the world.
R5GameplayDrawInput UprightRectangle(const std::array<float, 3>& center, float half_width,
    float half_height, std::uint32_t material, std::vector<R5CanonicalVertex>& vertices)
{
    static constexpr std::array<std::uint32_t, 12> Order = {0, 1, 3, 0, 3, 2, 0, 3, 1, 0, 2, 3};
    vertices.resize(4);
    for (std::size_t corner = 0; corner != 4; ++corner)
    {
        vertices[corner].position = {(corner & 1) != 0 ? half_width : -half_width,
            (corner & 2) != 0 ? half_height : -half_height, 0.f};
        vertices[corner].tangent_lod_factor = 0xffffffffu;
    }
    R5GameplayDrawInput draw;
    draw.world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        center[0], center[1], center[2], 1.f};
    draw.previous_world = draw.world;
    draw.bounding_sphere = {center[0], center[1], center[2], std::hypot(half_width, half_height)};
    draw.box = {{center[0], center[1], center[2], 0.f}, {half_width, half_height, 0.f, 0.f}};
    draw.material_index = material;
    draw.index_count = static_cast<std::uint32_t>(Order.size());
    draw.dynamic_canonical_vertices = vertices;
    draw.dynamic_indices = Order;
    draw.vegetation_color_scale[3] = 1.f;
    return draw;
}

// The third frame of a still camera leaves out what the second one has found hidden.
std::vector<std::byte> SettledDepth(ColorDevice& device, Shaders shaders)
{
    device.publish_graph(shaders);
    device.render_image();
    device.render_image();
    return ImageOf(CaptureFrame(device), "gameplay_near_solid_depth.depth").bytes;
}

// The wind carries the top of a tree out from behind a wall. The stiffness of its vertices is
// that of trees in Agroprom, far above 1.
void WindMovesTreesOutOfHiding()
{
    ColorDevice device;
    look_along_z(device.frame);
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const std::uint32_t wall = device.core.create_sampled_opaque_material(texture).slot;
    const std::uint32_t leaf =
        device.core.create_sampled_opaque_material(texture, {}, R4MaterialRecipe::AlphaTest).slot;
    for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
    {
        Require(frame != 500, "the texture did not arrive");
        device.render_image();
    }
    constexpr float Wind = .3f;
    constexpr std::int16_t Stiffness = 5734; // 2.8
    device.frame.wind_direction_and_strength = {Wind, 0.f, 0.f, 0.f};
    device.frame.vegetation_wave = {}; // All vertices are at the end of their way.
    for (const bool leaves : {false, true})
    {
        const std::string name = leaves ? "leaves" : "a trunk";
        std::array<std::vector<R5CanonicalVertex>, 2> vertices;
        device.draws = {UprightRectangle({-6.f, 0.f, 10.f}, 6.f, 6.f, wall, vertices[0])};
        const std::vector<std::byte> alone = SettledDepth(device, Shaders::Shipped);
        // It stands behind the wall, 1.5 m from its end, and its top moves by 2.52 m.
        R5GameplayDrawInput tree =
            UprightRectangle({-2.f, 1.5f, 14.f}, .5f, 1.5f, leaves ? leaf : wall, vertices[1]);
        tree.family = R5GameplayShaderFamily::Tree;
        tree.world[13] = tree.previous_world[13] = 0.f; // The root.
        std::array<VertexTree, 4> packed;
        for (std::size_t corner = 0; corner != 4; ++corner)
        {
            vertices[1][corner].position[1] += 1.5f;
            vertices[1][corner].vegetation_rigidity = corner < 2 ? 0.f : Stiffness / 2048.f;
            std::ranges::copy(vertices[1][corner].position, packed[corner].position);
            packed[corner].texcoord[2] = corner < 2 ? 0 : Stiffness;
        }
        const float sway = r5_tree_sway(std::as_bytes(std::span(packed)), {0.f, 1.f, 0.f});
        const float radius = tree.bounding_sphere[3];
        r5_add_room_for_wind(tree, sway, Wind, 0.f);
        device.draws.push_back(tree);
        const std::vector<std::byte> all = SettledDepth(device, Shaders::WithoutHiddenTest);
        // Leaves write their depth in a later pass of the same image.
        Require(all != alone, name + ": the wind does not move the top out from behind the wall");
        Require(SettledDepth(device, Shaders::Shipped) == all, name + ": the top is missing");
        Require(std::abs(sway - 3.f * Stiffness / 2048.f) < 1e-5f, "the sway of the tree is " + std::to_string(sway));
        Require(std::abs(tree.bounding_sphere[3] - radius - sway * Wind) < 1e-5f &&
                std::abs(tree.box.extent[0] - .5f - sway * Wind) < 1e-5f && tree.box.extent[1] == 1.5f &&
                tree.box.extent[2] == 0.f, "the bounds of the tree have the wrong room");
    }
}

void HiddenThingsAreNotMissed()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    r4::Scene daylight = DaylightScene();
    std::ranges::copy(r4::normalize({.4f, -.5f, .77f}), daylight.sun_direction.begin());
    device.set_environment(daylight);
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const auto material = device.core.create_sampled_opaque_material(texture);
    const auto leaf = device.core.create_sampled_opaque_material(texture, {}, R4MaterialRecipe::AlphaTest);
    std::mt19937 random(17);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    // The camera looks along z. It moves by moving the scene.
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    const std::array<float, 16> origin = device.frame.view_projection;
    const std::array<float, 16> inverse_origin = device.frame.inverse_view_projection;
    const auto look_from = [&](const std::array<float, 3>& place) {
        device.frame.view_projection = origin;
        device.frame.inverse_view_projection = inverse_origin;
        for (std::size_t row = 0; row != 4; ++row)
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
                device.frame.view_projection[row * 4 + 3] -= origin[row * 4 + axis] * place[axis];
        }
        // The world is the place of the camera more.
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            for (std::size_t column = 0; column != 4; ++column)
                device.frame.inverse_view_projection[axis * 4 + column] +=
                    place[axis] * inverse_origin[12 + column];
        }
        std::ranges::copy(place, device.frame.camera_position.begin());
    };
    std::list<std::vector<R5CanonicalVertex>> vertices;
    std::list<std::vector<std::uint32_t>> indices;
    // A box of six sides, or a tree whose top sways.
    const auto add_box = [&](const std::array<float, 3>& center, const std::array<float, 3>& extent,
                             bool tree, bool leaves) {
        R5GameplayDrawInput draw;
        draw.world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
            center[0], center[1], center[2], 1.f};
        // The wind moves a point of a tree by its height above the foot.
        const float foot = tree ? extent[1] : 0.f;
        draw.world[13] -= foot;
        draw.previous_world = draw.world;
        auto& points = vertices.emplace_back();
        auto& order = indices.emplace_back();
        const std::uint32_t color = 0xff000000u | random() % 0x1000000u;
        float sway = 0.f;
        for (std::uint32_t corner = 0; corner != 8; ++corner)
        {
            R5CanonicalVertex& vertex = points.emplace_back();
            for (std::size_t axis = 0; axis != 3; ++axis)
                vertex.position[axis] = (corner >> axis & 1) != 0 ? extent[axis] : -extent[axis];
            vertex.position[1] += foot;
            vertex.tangent_lod_factor = color;
            // The tops of the tall ones move most.
            vertex.vegetation_rigidity = !tree ? 0.f : extent[1] < 1.9f ? between(0.f, 3.f) :
                (corner & 2) != 0 ? 1.f : 0.f;
            sway = std::max(sway, std::abs(vertex.position[1] * vertex.vegetation_rigidity));
            vertex.uv0 = {between(0.f, 1.f), between(0.f, 1.f)};
        }
        // Both windings, so that one of them faces the camera.
        for (const std::uint32_t index : {0u, 1u, 3u, 0u, 3u, 2u, 4u, 5u, 7u, 4u, 7u, 6u, 0u, 1u, 5u, 0u, 5u, 4u,
                 2u, 3u, 7u, 2u, 7u, 6u, 0u, 2u, 6u, 0u, 6u, 4u, 1u, 3u, 7u, 1u, 7u, 5u})
            order.push_back(index);
        for (std::size_t triangle = 0; triangle != 36; triangle += 3)
        {
            for (const std::size_t corner : {0u, 2u, 1u})
                order.push_back(std::uint32_t{order[triangle + corner]});
        }
        draw.bounding_sphere = {center[0], center[1], center[2],
            std::hypot(extent[0], extent[1], extent[2])};
        draw.box = {{center[0], center[1], center[2], 0.f}, {extent[0], extent[1], extent[2], 0.f}};
        r5_add_room_for_wind(draw, sway, device.frame.wind_direction_and_strength[0],
            device.frame.wind_direction_and_strength[2]);
        draw.material_index = leaves ? leaf.slot : material.slot;
        draw.index_count = static_cast<std::uint32_t>(order.size());
        draw.family = tree ? R5GameplayShaderFamily::Tree : R5GameplayShaderFamily::RigidOpaque;
        draw.dynamic_canonical_vertices = points;
        draw.dynamic_indices = order;
        draw.vegetation_color_scale[3] = 1.f;
        device.draws.push_back(draw);
    };
    for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
    {
        Require(frame != 500, "the texture did not arrive");
        device.render_image();
    }
    // Until all textures of the light are there.
    for (int frame = 0; frame != 8; ++frame)
        device.render_image();
    std::size_t covered = 0;
    for (int scene = 0; scene != 4; ++scene)
    {
        device.draws.clear();
        vertices.clear();
        indices.clear();
        device.frame.wind_direction_and_strength = {scene % 2 == 0 ? .6f : -.6f, 0.f, between(-.3f, .3f), 1.f};
        device.frame.vegetation_wave = {between(.1f, 2.f), between(.1f, 2.f), between(.1f, 2.f), 0.f};
        // Walls with gaps between them, and many things before and behind them.
        for (int wall = 0; wall != 14; ++wall)
            add_box({between(-14.f, 14.f), between(-3.f, 3.f), between(5.f, 22.f)},
                {between(1.f, 6.f), between(1.f, 6.f), between(.05f, .4f)}, false, false);
        for (int thing = 0; thing != 700; ++thing)
        {
            const float size = std::exp(between(-4.f, .3f));
            std::array<float, 3> extent = {
                size * between(.2f, 1.f), size * between(.2f, 1.f), size * between(.2f, 1.f)};
            // Wires, which are long but can lie between the centers of the pixels.
            if (thing % 5 == 2)
            {
                extent = {.003f, .003f, .003f};
                extent[static_cast<std::size_t>(thing / 5 % 3)] = between(1.f, 8.f);
            }
            add_box({between(-40.f, 40.f), between(-15.f, 15.f), between(-3.f, 70.f)}, extent,
                thing % 4 == 0, thing % 3 == 0);
            // Cubes beside the view, with only an edge in it: the side of the view leans by 1.6.
            if (thing % 5 == 0)
            {
                const float z = between(1.5f, 20.f), size = z * between(.03f, .2f);
                add_box({(thing % 2 == 0 ? 1.f : -1.f) * (1.6f * z + size * between(2.2f, 2.6f)),
                    between(-.7f, .7f) * z, z}, {size, size, size}, false, false);
            }
            // Tall and thin ones sway far, also into the view from beside it.
            if (thing % 3 == 0)
            {
                const float z = between(2.f, 25.f), height = between(3.f, 6.f);
                add_box({(thing % 2 == 0 ? 1.f : -1.f) * (1.6f * z + between(2.f, 14.f)), between(-3.f, 1.f), z},
                    {between(.1f, .4f), height, between(.1f, .4f)}, true, thing % 9 == 0);
            }
            if (thing % 7 == 0)
                add_box({between(-25.f, 25.f), between(-6.f, 6.f), between(3.f, 40.f)},
                    {between(.05f, .3f), between(2.f, 5.f), between(.05f, .3f)}, true, thing % 3 == 0);
            // Some have no bounds.
            if (thing % 50 == 7)
                device.draws.back().box = {};
        }
        // The things cast shadows of the sun and of a lamp.
        device.sun_shadow = SunShadow(daylight);
        device.lights.clear();
        device.local_shadows.clear();
        FrameLight lamp;
        lamp.type = FrameLightType::Point;
        lamp.range = 14.f;
        for (std::size_t axis = 0; axis != 3; ++axis)
            lamp.position[axis] = std::array{between(-4.f, 4.f), between(-2.f, 2.f), between(3.f, 9.f)}[axis];
        AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), 0);
        // A few small steps, then a jump.
        std::array<std::array<float, 3>, 6> path;
        std::array<float, 3> camera = {between(-3.f, 3.f), between(-1.f, 1.f), 0.f};
        for (std::size_t step = 0; step != path.size(); ++step)
        {
            const float far = step == 3 ? 6.f : .15f;
            for (float& axis : camera)
                axis += between(-far, far);
            path[step] = camera;
        }
        // Each variant takes the whole way, because a frame begins with what the last one showed.
        std::array<std::vector<std::vector<CapturedImage>>, 3> frames;
        for (std::size_t variant = 0; variant != 3; ++variant)
        {
            device.publish_graph(std::array{Shaders::Shipped, Shaders::WithoutHiddenTest,
                Shaders::WithoutSphereTest}[variant]);
            for (std::size_t step = 0; step != path.size(); ++step)
            {
                device.frame.vegetation_wave[3] = .4f * static_cast<float>(step);
                look_from(path[step]);
                frames[variant].push_back(CaptureFrame(device));
            }
        }
        for (std::size_t step = 0; step != path.size(); ++step)
        {
            for (const std::size_t other : {1U, 2U})
            {
                // Where two things cross, both can have the same depth to the last bit. The one
                // drawn last is seen then, and the threads of the GPU decide that. A missing
                // thing changes the depth, and a missing shadow the light of the same surface.
                std::vector<bool> tie(std::size_t{Width} * Height);
                for (const std::string_view source : {"gameplay_near_solid_depth.depth", "gameplay_rigid.albedo",
                         "gameplay_rigid.normal", "gameplay_rigid.material", "gameplay_lighting.sceneColor"})
                {
                    const std::vector<std::byte>& left = ImageOf(frames[0][step], source).bytes;
                    const std::vector<std::byte>& right = ImageOf(frames[other][step], source).bytes;
                    const std::size_t pixel_size = left.size() / tie.size();
                    const bool surface = source.starts_with("gameplay_rigid.");
                    int wrong = 0;
                    for (std::size_t pixel = 0; pixel != tie.size(); ++pixel)
                    {
                        if (std::memcmp(left.data() + pixel * pixel_size, right.data() + pixel * pixel_size,
                                pixel_size) == 0)
                            continue;
                        wrong += !surface && !tie[pixel];
                        tie[pixel] = tie[pixel] || surface;
                    }
                    Require(wrong == 0 && std::ranges::count(tie, true) <= 8,
                        "scene " + std::to_string(scene) + ", step " + std::to_string(step) + ": " +
                        std::to_string(wrong) + " pixels of " + std::string(source) + " change when " +
                        (other == 1 ? "hidden things" : "things beside a view") + " are left out");
                }
            }
            const std::vector<std::byte>& depths = ImageOf(frames[0][step], "gameplay_near_solid_depth.depth").bytes;
            for (std::size_t pixel = 0; pixel != depths.size(); pixel += sizeof(float))
            {
                float depth;
                std::memcpy(&depth, depths.data() + pixel, sizeof(depth));
                covered += depth < 1.f;
            }
        }
    }
    Log.write("hidden things: " + std::to_string(covered) + " pixels show something");
    Require(covered > 3'000'000, "the scenes show too little");
}

// The order of the leaves must neither lose one nor draw another twice, also when there are
// too many to order.
void OrderedLeavesCastTheSameShadows()
{
    ColorDevice device;
    device.publish_graph();
    const std::array<TextureHandle, 2> textures = {
        device.create_solid({.5f, .5f, .5f}), device.create_solid({.1f, .5f, .3f})};
    const auto ground = device.core.create_sampled_opaque_material(textures[0]);
    const auto leaf = device.core.create_sampled_opaque_material(
        textures[1], {}, R4MaterialRecipe::AlphaTest);
    std::mt19937 random(3);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::array<std::vector<std::byte>, 3> bare;
    for (const int leaves : {0, 1, 70, 700, 1500})
    {
        r4::Scene scene = DaylightScene();
        scene.sun_direction = {.3f, -.6f, .74f};
        device.set_environment(scene);
        look_along_z(device.frame, 1.17f, .66f);
        device.sun_shadow = SunShadow(scene);
        device.draws.clear();
        device.triangles.clear();
        device.add_draw(ground, 30.f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
        for (auto& corner : device.triangles.back())
        {
            corner.position[0] *= 30.f;
            corner.position[1] *= 30.f;
        }
        for (int index = 0; index != leaves; ++index)
        {
            device.add_draw(leaf, 1.f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
                R5GameplayDrawShadowOnly);
            const std::array<float, 3> center = {between(-12.f, 12.f), between(-7.f, 7.f), between(1.f, 28.f)};
            for (auto& corner : device.triangles.back())
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    corner.position[axis] = center[axis] + between(-.5f, .5f);
            }
            // Some have no bounds.
            device.draws.back().bounding_sphere = {center[0], center[1], center[2],
                index % 9 == 0 ? -1.f : .87f};
        }
        for (int frame = 0; !std::ranges::all_of(textures, [&](TextureHandle texture) {
                 return device.core.sampled_image_ready(texture); }); ++frame)
        {
            Require(frame != 500, "the textures did not arrive");
            device.render_image();
        }
        device.publish_graph();
        const std::vector<CapturedImage> ordered = CaptureFrame(device);
        device.publish_graph(Shaders::WithoutLeafOrder);
        const std::vector<CapturedImage> usual = CaptureFrame(device);
        bool changed = false;
        for (std::size_t index = 0; index != 3; ++index)
        {
            const std::string map = "gameplay_sun_shadow_opaque" + std::to_string(index) + ".depth";
            if (leaves == 0)
                bare[index] = ImageOf(ordered, map).bytes;
            changed |= ImageOf(ordered, map).bytes != bare[index];
            Require(ImageOf(ordered, map).bytes == ImageOf(usual, map).bytes,
                std::to_string(leaves) + " leaves change " + map + " with their order");
        }
        Require(leaves < 70 || changed, "the leaves cast no shadow");
    }
}

// Swaying leaves have both sides in one copy of their triangles. That must look like the two
// copies in the files of the game, and nothing else may show its back.
void OneCopyOfALeafLooksTheSame()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.17f, .66f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    device.frame.wind_direction_and_strength = {.2f, 0.f, -.3f, 1.f};
    device.frame.vegetation_wave = {.7f, .3f, 1.1f, 4.f};

    std::vector<std::array<float, 4>> stripes;
    for (int row = 0; row != 64; ++row)
        stripes.push_back({.1f, .5f, .3f, row % 16 < 9 ? 1.f : 0.f});
    const std::array<TextureHandle, 1> textures = {device.create_texture(stripes)};
    using enum R4MaterialRecipe;
    const auto material = [&](R4MaterialRecipe recipe) {
        const auto created = device.core.create_sampled_opaque_material(textures[0], {}, recipe);
        Require(valid_handle_value(created), "material was not created");
        return created.slot;
    };
    const std::uint32_t leaf = material(TreeWindBlend), fence = material(AlphaTest);

    std::mt19937 random(5);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::list<std::vector<R5CanonicalVertex>> vertices;
    std::list<std::vector<std::uint32_t>> indices;
    constexpr std::uint32_t Leaves = 60;
    // Near leaves have a pass of their own.
    for (int tree = 0; tree != 40; ++tree)
    {
        const bool sways = tree % 5 != 4;
        auto& points = vertices.emplace_back();
        auto& order = indices.emplace_back();
        const auto light = [&] { return static_cast<std::uint32_t>(between(0.f, 255.f)); };
        for (std::uint32_t corner = 0; corner != 3 * Leaves; ++corner)
        {
            R5CanonicalVertex& vertex = points.emplace_back();
            for (float& axis : vertex.position)
                axis = between(-1.f, 1.f);
            vertex.uv0 = {between(0.f, 2.f), between(0.f, 2.f)};
            vertex.vegetation_rigidity = between(0.f, 1.f);
            vertex.normal_hemi = 0x8080ffU | light() << 24U;
            vertex.tangent_lod_factor = 0x80ff80U | light() << 24U;
            order.push_back(corner);
        }
        for (std::uint32_t first = 0; first != 3 * Leaves && sways; first += 3)
        {
            for (const std::uint32_t corner : {2U, 1U, 0U})
            {
                order.push_back(static_cast<std::uint32_t>(points.size()));
                R5CanonicalVertex back = points[first + corner];
                back.normal_hemi = 0x8080ffU | back.tangent_lod_factor >> 24U << 24U;
                points.push_back(back);
            }
        }
        R5GameplayDrawInput draw;
        const float distance = tree % 2 == 0 ? between(3.f, 30.f) : between(45.f, 60.f);
        const std::array<float, 3> center = {
            distance * between(-.5f, .5f), distance * between(-.3f, .3f), distance};
        const float size = distance / 10.f;
        draw.world = {size, 0.f, 0.f, 0.f, 0.f, size, 0.f, 0.f, 0.f, 0.f, size, 0.f,
            center[0], center[1], center[2], 1.f};
        draw.previous_world = draw.world;
        draw.bounding_sphere = {center[0], center[1], center[2], 1.8f * size};
        draw.material_index = sways ? leaf : fence;
        draw.index_count = static_cast<std::uint32_t>(order.size());
        draw.family = sways ? R5GameplayShaderFamily::Tree : R5GameplayShaderFamily::RigidAlphaTest;
        draw.dynamic_canonical_vertices = points;
        draw.dynamic_indices = order;
        draw.vegetation_color_scale[3] = .8f;
        draw.vegetation_color_bias[3] = .1f;
        device.draws.push_back(draw);
    }
    for (int frame = 0; !device.core.sampled_image_ready(textures[0]); ++frame)
    {
        Require(frame != 500, "the texture did not arrive");
        device.render_image();
    }

    const std::vector<CapturedImage> both = CaptureFrame(device);
    for (R5GameplayDrawInput& draw : device.draws)
    {
        if (draw.family != R5GameplayShaderFamily::Tree)
            continue;
        draw.index_count /= 2;
        draw.dynamic_indices = draw.dynamic_indices.first(draw.index_count);
        draw.flags = R5GameplayDrawTwoSided;
    }
    const std::vector<CapturedImage> one = CaptureFrame(device);

    // The other winding rounds differently.
    constexpr std::size_t Pixels = std::size_t{Width} * Height;
    const auto& depths = ImageOf(both, "gameplay_near_solid_depth.depth").bytes;
    std::size_t covered = 0, different = 0;
    for (std::size_t pixel = 0; pixel != Pixels; ++pixel)
    {
        std::array<float, 2> depth;
        std::memcpy(&depth[0], depths.data() + pixel * 4, 4);
        std::memcpy(&depth[1], ImageOf(one, "gameplay_near_solid_depth.depth").bytes.data() + pixel * 4, 4);
        covered += depth[0] < 1.f;
        bool same = std::abs(depth[0] - depth[1]) < 3e-7f;
        for (const char* source : {"gameplay_rigid.albedo", "gameplay_rigid.material"})
        {
            for (std::size_t channel = 0; channel != 4; ++channel)
            {
                const auto value = [&](const auto& images) {
                    return std::to_integer<int>(ImageOf(images, source).bytes[pixel * 4 + channel]); };
                same &= std::abs(value(both) - value(one)) <= 1;
            }
        }
        different += !same;
    }
    Log.write("one copy of a leaf: " + std::to_string(different) + " of " + std::to_string(covered) +
        " pixels are different");
    Require(covered > 100'000, "the scene has too few leaves");
    // Where the alpha is exactly at its reference, only one of the copies may pass.
    Require(different <= covered / 20'000, std::to_string(different) + " of " + std::to_string(covered) +
        " pixels are different");
}

// The game has each leaf twice, wound both ways and with vertices of their own. Shadow maps
// draw only the first copies of a draw with R5GameplayDrawCopies.
void OneCopyOfALeafCastsTheSameShadow()
{
    ColorDevice device;
    device.publish_graph();
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {.3f, -.6f, .74f};
    device.set_environment(scene);
    look_along_z(device.frame, 1.17f, .66f);
    device.sun_shadow = SunShadow(scene);
    device.frame.wind_direction_and_strength = {.2f, 0.f, -.3f, 1.f};
    device.frame.vegetation_wave = {.7f, .3f, 1.1f, 4.f};
    FrameLight lamp;
    lamp.position[1] = 4.f;
    lamp.position[2] = 1.f;
    lamp.direction[1] = -.3f;
    lamp.direction[2] = .954f;
    lamp.range = 40.f;
    lamp.cone = 1.6f;
    AddSpot(device, lamp, 0, R5GameplayInvalidIndex);

    std::vector<std::array<float, 4>> stripes;
    for (int row = 0; row != 64; ++row)
        stripes.push_back({.1f, .5f, .3f, row % 16 < 9 ? 1.f : 0.f});
    const std::array<TextureHandle, 2> textures = {
        device.create_solid({.5f, .5f, .5f}), device.create_texture(stripes)};
    const auto ground = device.core.create_sampled_opaque_material(textures[0]);
    const auto leaf = device.core.create_sampled_opaque_material(
        textures[1], {}, R4MaterialRecipe::TreeWindBlend);
    device.add_draw(ground, 30.f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, R5GameplayDrawCameraOnly);
    for (auto& corner : device.triangles.back())
    {
        corner.position[0] *= 30.f;
        corner.position[1] *= 30.f;
    }

    std::mt19937 random(5);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::list<std::vector<R5CanonicalVertex>> vertices;
    std::list<std::vector<std::uint32_t>> indices;
    constexpr std::uint32_t Leaves = 60;
    const std::size_t first_tree = device.draws.size();
    for (int tree = 0; tree != 40; ++tree)
    {
        auto& points = vertices.emplace_back();
        auto& order = indices.emplace_back();
        for (std::uint32_t corner = 0; corner != 3 * Leaves; ++corner)
        {
            R5CanonicalVertex& vertex = points.emplace_back();
            for (float& axis : vertex.position)
                axis = between(-1.f, 1.f);
            vertex.uv0 = {between(0.f, 2.f), between(0.f, 2.f)};
            vertex.vegetation_rigidity = between(0.f, 1.f);
            order.push_back(corner);
        }
        for (std::uint32_t first = 0; first != 3 * Leaves; first += 3)
        {
            for (const std::uint32_t corner : {2u, 1u, 0u})
            {
                order.push_back(static_cast<std::uint32_t>(points.size()));
                points.push_back(R5CanonicalVertex(points[first + corner]));
            }
        }
        R5GameplayDrawInput draw;
        const std::array<float, 3> center = {between(-9.f, 9.f), between(-5.f, 5.f), between(3.f, 27.f)};
        draw.world = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f,
            center[0], center[1], center[2], 1.f};
        draw.previous_world = draw.world;
        draw.bounding_sphere = {center[0], center[1], center[2], 1.8f};
        draw.material_index = leaf.slot;
        draw.index_count = static_cast<std::uint32_t>(order.size());
        draw.family = R5GameplayShaderFamily::Tree;
        draw.dynamic_canonical_vertices = points;
        draw.dynamic_indices = order;
        draw.vegetation_color_scale[3] = 1.f;
        device.draws.push_back(draw);
    }
    for (int frame = 0; !std::ranges::all_of(textures, [&](TextureHandle texture) {
             return device.core.sampled_image_ready(texture); }); ++frame)
    {
        Require(frame != 500, "the textures did not arrive");
        device.render_image();
    }

    const auto trees = std::span(device.draws).subspan(first_tree);
    const auto capture_with = [&](std::uint32_t flags) {
        for (R5GameplayDrawInput& tree : trees)
            tree.flags = flags;
        return CaptureFrame(device);
    };
    Require(ImageOf(capture_with(0), "gameplay_rigid.albedo").bytes ==
            ImageOf(capture_with(R5GameplayDrawCopies), "gameplay_rigid.albedo").bytes,
        "the camera lost a side of a leaf");
    // Trees that sway, and those of the level that stand still, whose shadows lamps keep.
    for (const std::uint32_t kind : {0U, R5GameplayDrawLevel | R5GameplayDrawTreeStatic})
    {
        // The maps hold only what the picture shows, so it must be the same for all of these.
        const auto resize = [&](const auto& size) {
            for (R5GameplayDrawInput& tree : trees)
            {
                tree.index_count = size(tree.index_count);
                tree.dynamic_indices = {tree.dynamic_indices.data(), tree.index_count};
            }
        };
        const std::uint32_t common = R5GameplayDrawShadowOnly | kind;
        const std::vector<CapturedImage> both = capture_with(common);
        const std::vector<CapturedImage> one = capture_with(common | R5GameplayDrawCopies);
        resize([](std::uint32_t count) { return count / 2; });
        const std::vector<CapturedImage> half = capture_with(common);
        resize([](std::uint32_t count) { return count * 2; });

        for (std::size_t index = 0; index != 4; ++index)
        {
            const bool sun = index != 3;
            const std::string map = sun ? "gameplay_sun_shadow_opaque" + std::to_string(index) + ".depth" :
                "gameplay_local_shadow_clear.depth";
            const auto& expected = ImageOf(both, map).bytes;
            const auto& actual = ImageOf(one, map).bytes;
            Require(actual == ImageOf(half, map).bytes, map + " has more or less than the first copies");
            // The other winding rounds differently. That must be nothing beside the bias of the
            // sun, or beside the precision of 32 bits for the lamp.
            const float allowed = sun ? std::abs(device.sun_shadow.depth_bias[index]) / 10.f : 3e-7f;
            std::size_t covered = 0;
            std::size_t different = 0;
            for (std::size_t offset = 0; offset != expected.size(); offset += sizeof(float))
            {
                std::array<float, 2> depths;
                std::memcpy(&depths[0], expected.data() + offset, sizeof(float));
                std::memcpy(&depths[1], actual.data() + offset, sizeof(float));
                covered += depths[0] < 1.f;
                different += std::abs(depths[0] - depths[1]) > allowed;
            }
            Log.write(map + ": " + std::to_string(different) + " of " + std::to_string(covered) +
                " texels are different");
            Require(covered > 300, map + " is empty");
            // Where the alpha is exactly at its reference, only one of the copies may pass.
            Require(different <= 1 + covered / 20'000, map + ": " + std::to_string(different) + " of " +
                std::to_string(covered) + " texels are different");
        }
    }
}

// A ground without anything above it must not shade itself in any of the three maps, nor
// where they meet, and a roof must shade all of it, up to the end of the last map.
void SunMapsMeetWithoutSeams()
{
    ColorDevice device;
    constexpr int Width = 480;
    constexpr int Height = 270;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    const auto material = device.core.create_sampled_opaque_material(device.create_solid({.5f, .5f, .5f}));
    std::array<std::size_t, 3> users = {};
    for (const std::array<float, 3> sun : {std::array{.3f, -.9f, .2f}, {.8f, -.5f, -.4f}, {-.6f, -.3f, .7f},
             {.95f, -.12f, .1f}, {.1f, -.15f, -.95f}, {0.f, -1.f, .01f}})
    {
        for (const R5SunQuality quality : {R5SunQuality::Low, R5SunQuality::Medium, R5SunQuality::Ultra})
        {
            const std::string name = "sun " + std::to_string(sun[0]) + " " + std::to_string(sun[1]) +
                " at quality " + std::to_string(static_cast<int>(quality));
            r4::Scene scene = DaylightScene();
            std::ranges::copy(r4::normalize({sun[0], sun[1], sun[2]}), scene.sun_direction.begin());
            device.set_environment(scene);
            look_along_z(device.frame, 1.17f, .66f);
            device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
            const R5SunQualitySettings settings = r5_sun_quality(quality, 2048);
            if (device.core.set_sun_shadow_sizes(settings.resolutions))
                device.publish_graph();
            device.sun_shadow = SunShadow(scene, .66f, settings);
            device.draws.clear();
            device.triangles.clear();
            const auto add = [&](float height, std::uint32_t flags) {
                // Its normal points up.
                device.add_draw(material, 1.f, 0xff80ff80u, R5GameplayShaderFamily::RigidOpaque, flags);
                device.triangles.back()[0].position = {-4000.f, height, -4000.f};
                device.triangles.back()[1].position = {4000.f, height, -4000.f};
                device.triangles.back()[2].position = {0.f, height, 6000.f};
            };
            const auto sunlight = [&](const char* what, bool lit) {
                const auto capture = [&] {
                    device.publish_graph();
                    return CaptureFrame(device);
                };
                const std::vector<CapturedImage> images = capture();
                const std::uint32_t maps = std::exchange(device.sun_shadow.settings[0], 0U);
                const auto color = device.frame.sun_color;
                if (!lit)
                    device.frame.sun_color = {};
                const std::vector<CapturedImage> expected = capture();
                device.sun_shadow.settings[0] = maps;
                device.frame.sun_color = color;
                const CapturedImage& depths = ImageOf(images, "gameplay_near_solid_depth.depth");
                const auto& left = ImageOf(images, "gameplay_lighting.sceneColor").bytes;
                const auto& right = ImageOf(expected, "gameplay_lighting.sceneColor").bytes;
                const std::size_t size = left.size() / (std::size_t{Width} * Height);
                std::size_t wrong = 0;
                for (int pixel = 0; pixel != Width * Height; ++pixel)
                {
                    float depth;
                    std::memcpy(&depth, depths.bytes.data() + pixel * 4, sizeof(depth));
                    if (depth >= 1.f)
                        continue;
                    // The ground is 2 m below the camera.
                    const double y = ((pixel / Width + .5) / Height * 2 - 1) * .66;
                    const double z = 2 / std::abs(y);
                    const double x = ((pixel % Width + .5) / Width * 2 - 1) * 1.17 * z;
                    const double distance = std::sqrt(x * x + 4 + z * z);
                    if (distance > 159)
                        continue;
                    ++users[distance < 8 ? 0 : distance < 39 ? 1 : 2];
                    wrong += std::memcmp(left.data() + pixel * size, right.data() + pixel * size, size) != 0;
                }
                Require(wrong == 0, name + ": " + std::to_string(wrong) + " pixels of " + what);
            };
            add(-2.f, 0);
            sunlight("a free ground are dark", true);
            for (const float height : {3.f, 5.f})
                add(height, R5GameplayDrawShadowOnly);
            sunlight("a ground under a roof are lit", false);
        }
    }
    Log.write("ground: " + std::to_string(users[0]) + " near, " + std::to_string(users[1]) + " middle, " +
        std::to_string(users[2]) + " far pixels");
    Require(std::ranges::min(users) > 50'000, "the ground does not use all maps");
}

// Leaves before a wall. A pixel skips the samples only if they would all give the same.
// Otherwise the soft edges get squares that are fully lit or dark.
void SoftSunShadowsHaveNoHoles()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const auto material = device.core.create_sampled_opaque_material(texture);
    std::mt19937 random(9);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    std::size_t fewest = std::numeric_limits<std::size_t>::max();
    for (const R5SunQuality quality : {R5SunQuality::Medium, R5SunQuality::High, R5SunQuality::Ultra,
             R5SunQuality::Extreme})
    {
        // In the near and in the middle map.
        for (const float wall : {3.f, 32.f})
        {
            r4::Scene scene = DaylightScene();
            std::ranges::copy(r4::normalize({.4f, -.3f, .8f}), scene.sun_direction.begin());
            device.set_environment(scene);
            look_along_z(device.frame, wall < 9.f ? .5f : .15f, wall < 9.f ? .28f : .084f);
            device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
            const R5SunQualitySettings settings = r5_sun_quality(quality, 2048);
            const bool resized = device.core.set_sun_shadow_sizes(settings.resolutions);
            if (resized)
                device.publish_graph();
            device.sun_shadow = SunShadow(scene, .66f, settings);
            device.draws.clear();
            device.triangles.clear();
            device.add_draw(material, wall, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
            for (auto& corner : device.triangles.back())
            {
                corner.position[0] *= 2.f * wall;
                corner.position[1] *= 2.f * wall;
            }
            const float size = wall < 9.f ? .06f : .18f;
            for (int leaf = 0; leaf != 500; ++leaf)
            {
                const float away = between(.6f, 6.f);
                const std::array<float, 3> center = {
                    between(-.55f, .55f) * wall * (wall < 9.f ? 1.f : .3f) - scene.sun_direction[0] * away,
                    between(-.3f, .3f) * wall * (wall < 9.f ? 1.f : .3f) - scene.sun_direction[1] * away,
                    wall - scene.sun_direction[2] * away};
                device.add_draw(material, 1.f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque,
                    R5GameplayDrawShadowOnly);
                for (auto& corner : device.triangles.back())
                {
                    for (std::size_t axis = 0; axis != 3; ++axis)
                        corner.position[axis] = center[axis] + between(-size, size);
                }
            }
            for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
            {
                Require(frame != 500, "the texture did not arrive");
                device.render_image();
            }
            const auto light = [&](Shaders shaders) {
                device.publish_graph(shaders);
                // The exposure of a new graph settles first.
                for (int frame = 0; frame != 3; ++frame)
                    device.render_image();
                return ImageOf(CaptureFrame(device), "gameplay_lighting.sceneColor").bytes;
            };
            const std::vector<std::byte> searched = light(Shaders::Shipped);
            const std::vector<std::byte> filtered = light(Shaders::WithoutBlockerSearch);
            const std::size_t pixel_size = searched.size() / (std::size_t{Width} * Height);
            std::vector<double> lights;
            std::size_t wrong = 0;
            for (std::size_t offset = 0; offset != searched.size(); offset += pixel_size)
            {
                lights.push_back(std::to_integer<int>(searched[offset]));
                // The search ignores a thousandth of a texel, which can round to one step.
                wrong += std::abs(lights.back() - std::to_integer<int>(filtered[offset])) > 1.;
            }
            const auto [dark, lit] = std::ranges::minmax(lights);
            const auto soft = std::ranges::count_if(lights, [&](double value) {
                return value > std::lerp(dark, lit, .3) && value < std::lerp(dark, lit, .7); });
            fewest = std::min<std::size_t>(fewest, soft);
            const std::string text = "quality " + std::to_string(static_cast<int>(quality)) + ", wall at " +
                std::to_string(wall) + ": " + std::to_string(wrong) + " wrong pixels, " +
                std::to_string(soft) + " in an edge";
            Log.write(text);
            Require(wrong == 0, text);
        }
    }
    Require(fewest > 5'000, "the leaves have too few soft edges: " + std::to_string(fewest));
}

// A thin board on the ground. Its shadow must begin at its foot at every quality.
void ShadowsBeginAtTheFootOfThings()
{
    ColorDevice device;
    constexpr int Width = 480;
    constexpr int Height = 270;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    const auto material = device.core.create_sampled_opaque_material(device.create_solid({.5f, .5f, .5f}));
    constexpr double Board = 2.6;
    std::string wrong;
    for (const auto& [name, quality] : {std::pair{"low", R5SunQuality::Low}, {"medium", R5SunQuality::Medium},
             {"high", R5SunQuality::High}, {"ultra", R5SunQuality::Ultra}, {"extreme", R5SunQuality::Extreme}})
    {
        r4::Scene scene = DaylightScene();
        // Toward the camera, 45 degrees high.
        scene.sun_direction = {0.f, -.7071f, -.7071f};
        device.set_environment(scene);
        look_along_z(device.frame, 16.f / 9.f, 1.f);
        device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
        const R5SunQualitySettings settings = r5_sun_quality(quality, 2048);
        if (device.core.set_sun_shadow_sizes(settings.resolutions))
            device.publish_graph();
        device.sun_shadow = SunShadow(scene, .66f, settings);
        device.draws.clear();
        device.triangles.clear();
        const auto add = [&](std::uint32_t flags, const std::array<std::array<float, 3>, 3>& corners) {
            device.add_draw(material, 1.f, 0xff80ff80u, R5GameplayShaderFamily::RigidOpaque, flags);
            for (std::size_t corner = 0; corner != 3; ++corner)
                device.triangles.back()[corner].position = corners[corner];
        };
        add(0, {{{-400.f, -2.f, -400.f}, {400.f, -2.f, -400.f}, {0.f, -2.f, 600.f}}});
        const float z = static_cast<float>(Board);
        add(R5GameplayDrawShadowOnly, {{{-3.f, -2.f, z}, {3.f, -2.f, z}, {3.f, -1.f, z}}});
        add(R5GameplayDrawShadowOnly, {{{-3.f, -2.f, z}, {3.f, -1.f, z}, {-3.f, -1.f, z}}});
        const auto brightness = [&](const std::vector<CapturedImage>& images, int row) {
            const CapturedImage& image = ImageOf(images, "gameplay_lighting.sceneColor");
            const std::size_t size = image.bytes.size() / (std::size_t{Width} * Height);
            return std::to_integer<int>(
                image.bytes[(std::size_t{Width} * row + Width / 2) * size]) / 255.;
        };
        device.publish_graph();
        const std::vector<CapturedImage> images = CaptureFrame(device);
        const std::uint32_t maps = std::exchange(device.sun_shadow.settings[0], 0U);
        const std::vector<CapturedImage> lit = CaptureFrame(device);
        device.sun_shadow.settings[0] = maps;
        device.frame.sun_color = {};
        const std::vector<CapturedImage> dark = CaptureFrame(device);
        double gap = 0;
        int rows = 0;
        for (int row = 0; row != Height; ++row)
        {
            // The rows that show the ground are on one side of the horizon.
            const double down = -((row + .5) / Height * 2 - 1);
            const double distance = Board - 2 / down;
            if (down <= 0 || distance < 0 || distance > .6)
                continue;
            ++rows;
            const double light = brightness(lit, row) - brightness(dark, row);
            Require(light > .01, "the ground gets no sunlight");
            if ((brightness(images, row) - brightness(dark, row)) / light > .5)
                gap = std::max(gap, distance);
        }
        const std::string text = std::string(name) + ": the shadow begins " + std::to_string(gap * 100) +
            " cm behind the board, " + std::to_string(rows) + " rows";
        Log.write(text);
        if (rows <= 15 || gap >= .02)
            wrong += text + "; ";
    }
    Require(wrong.empty(), wrong);
}

// accum_volumetric_sun.ps and combine_volumetric.ps.
void SunShaftsMatchR4()
{
    Device device;
    r4::Scene sun;
    sun.sun_direction = {.6f, 0.f, .8f};
    constexpr std::array<double, 3> SunColor = {1.8, 1.2, .6};
    constexpr double Density = .9;
    constexpr int Samples = 15;
    constexpr double Wall = 20, Blocker = 4;
    double density = 0, tangent = 1, tangent_y = 1;
    bool adapts = false;
    device.frame_setup = [&](R5GpuFrameData& frame) {
        look_along_z(frame, static_cast<float>(tangent), static_cast<float>(tangent_y), .005);
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            frame.sun_direction[axis] = sun.sun_direction[axis];
            frame.sun_color[axis] = static_cast<float>(SunColor[axis]);
        }
        frame.environment_ambient = {.2f, .2f, .2f, 1};
        frame.sun_shafts = {static_cast<float>(density), Samples, 0, 0};
        if (adapts)
            frame.display_parameters = {1.5f, 1.f, .5f, 1.f / 6.f};
        device.scene.sun_shadow =
            SunShadow(sun, std::min(static_cast<float>(tangent_y), .66f));
    };
    const std::vector<std::uint32_t> materials =
        device.create_color_materials({{{120, 90, 60, 255}}});
    // A wall with sky below it, something right before the camera, and a screen
    // beside the view that shades the middle of it. The hands hold a thing 0.6 m away, and
    // about half of the samples are farther than the 0.3 m that R4 leaves out.
    constexpr double Hand = .6;
    const std::array<Quad, 3> scene = {
        quad(-1, -1, 1, .5, Wall, 0xff80ff80, 0), quad(-1, -1, -.8, -.8, .2, 0xff80ff80, 0),
        quad(-1, .2, -.8, .4, Hand, 0xff80ff80, 0)};
    const Quad screen({-14.f, -100.f, -5.f, 100.f}, static_cast<float>(Blocker), 0xff80ff80, 0);
    std::array<R5GameplayDrawInput, 4> draws = {opaque(scene[0], materials[0]),
        opaque(scene[1], materials[0]), opaque(screen, materials[0]),
        opaque(scene[2], materials[0])};
    draws[3].flags = static_cast<std::uint32_t>(RenderDomain::Hud);
    draws[3].family = R5GameplayShaderFamily::Hud;
    for (int frame = 0; frame != 8; ++frame)
        device.render(draws);
    ScreenshotImage dry, image;
    const auto capture = [&] {
        density = 0;
        dry = device.capture(draws);
        density = Density;
        image = device.capture(draws);
    };
    capture();

    // More light toward the sun. The camera looks along z.
    const auto expect_light = [&](std::uint32_t x, std::uint32_t y, double visible,
                                  const std::string& name) {
        const double towards = .6 - .4 * sun.sun_direction[2];
        Color expected = PixelColor(dry, x, y);
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const double light = Density * towards * visible * SunColor[channel];
            expected[channel] += light * (1 + light / (1.7 * 1.7)) / (1 + light);
        }
        RequirePixel(image, x, y, expected, name);
    };
    for (const std::uint32_t x : {40U, 160U, 300U})
        expect_light(x, 170, 1, "sun shafts in front of the sky");
    RequirePixel(image, 8, 8, PixelColor(dry, 8, 8), "sun shafts right before the camera");

    for (const std::uint32_t x : {4U, 11U, 18U, 25U})
    {
        constexpr std::uint32_t Y = 117;
        const double jitter_source = (x + .5) * .06711056 + (Y + .5) * .00583715;
        const double fraction = 52.9829189 * (jitter_source - std::floor(jitter_source));
        const double jitter = 2 * (fraction - std::floor(fraction)) - 1;
        int visible = 0;
        for (int index = 0; index != Samples; ++index)
            visible += Hand * (1 - index * (Samples - jitter) / (Samples * Samples)) > .3;
        expect_light(x, Y, static_cast<double>(visible) / Samples, "sun shafts before the hands");
    }

    // The screen reaches from "left" to -5.
    const auto check_shadow = [&](const std::string& view, double wall, double left) {
        const double slope = sun.sun_direction[0] / sun.sun_direction[2];
        // The map filters between texels, so the edges of the shadow are soft.
        const double soft_edge = 2.2 / sun.sun_direction[2] /
            (1024 * device.scene.sun_shadow.inverse_extents[2]);
        int shaded_pixels = 0;
        for (std::uint32_t x = 40; x < 320; x += 3)
        {
            constexpr std::uint32_t Y = 60;
            const double jitter_source = (x + .5) * .06711056 + (Y + .5) * .00583715;
            const double fraction = 52.9829189 * (jitter_source - std::floor(jitter_source));
            const double jitter = 2 * (fraction - std::floor(fraction)) - 1;
            const double stride = (Samples - jitter) / (Samples * Samples);
            int visible = 0;
            bool certain = true;
            for (int index = 0; index != Samples; ++index)
            {
                const double part = 1 - index * stride;
                const double z = wall * part, across = ((x + .5) / 160 - 1) * tangent * z;
                // Where the light of this point crosses the plane of the screen.
                const double crossing = across - slope * (z - Blocker);
                const bool shaded = z > Blocker && crossing > left && crossing < -5;
                visible += z > .3 && !shaded;
                certain = certain && (z < Blocker - .5 ||
                    std::min(std::abs(crossing - left), std::abs(crossing + 5)) > soft_edge);
            }
            if (!certain)
                continue;
            shaded_pixels += visible < Samples;
            expect_light(x, Y, static_cast<double>(visible) / Samples,
                "sun shafts in a " + view + " view, " + std::to_string(visible) + " lit samples");
        }
        Require(shaded_pixels >= 5, "too few pixels test the shadow in a " + view + " view");
    };
    check_shadow("wide", Wall, -14);

    // This wall is in the range of the last map, and the shadow of the screen falls on it.
    constexpr double DistantWall = 80;
    const Quad distant_wall = quad(-1, -1, 1, 1, DistantWall, PackedTowardCamera, 0);
    draws[0] = opaque(distant_wall, materials[0]);
    density = 0;
    const ScreenshotImage distant = device.capture(draws);
    const Color lit = PixelColor(distant, 160, 90);
    int inside = 0;
    for (std::uint32_t x = 0; x != 320; ++x)
    {
        const double crossing =
            ((x + .5) / 160 - 1) * DistantWall - .75 * (DistantWall - Blocker);
        // The filter covers three texels of 0.45 m.
        if (std::min(std::abs(crossing + 14), std::abs(crossing + 5)) < 2)
            continue;
        const bool shaded = crossing > -14 && crossing < -5;
        inside += shaded;
        const Color color = PixelColor(distant, x, 90);
        Require(shaded ? color[0] < lit[0] - .05 : color == lit,
            "the shadow of the screen on a distant wall is wrong at " + std::to_string(x));
    }
    Require(inside >= 5, "too few pixels lie in the shadow of the screen");
    // A scope: 15 degrees high, with the sun from the side. The screen shades the air
    // right before the camera.
    constexpr double FarWall = 40;
    const Quad far_wall = quad(-1, -1, 1, 1, FarWall, 0xff80ff80, 0);
    const Quad wide_screen(
        {-60.f, -100.f, -5.f, 100.f}, static_cast<float>(Blocker), 0xff80ff80, 0);
    draws[0] = opaque(far_wall, materials[0]);
    // Each ray begins on this wall, which would shade itself in such low light.
    draws[0].flags = R5GameplayDrawCameraOnly;
    draws[2] = opaque(wide_screen, materials[0]);
    const auto usual_sun = sun.sun_direction;
    sun.sun_direction = {.96f, 0.f, .28f};
    tangent_y = .1317;
    tangent = tangent_y * 16 / 9;
    capture();
    check_shadow("narrow", FarWall, -60);
    sun.sun_direction = usual_sun;
    tangent = tangent_y = 1;
    draws[2] = opaque(screen, materials[0]);
    draws[0] = opaque(scene[0], materials[0]);

    // The shafts brighten the picture that the exposure follows. The surface
    // right before the camera shows only the exposure.
    adapts = true;
    density = 0;
    for (int frame = 0; frame != 60; ++frame)
        device.render(draws);
    const double without = PixelColor(device.capture(draws), 8, 8)[0];
    density = Density;
    for (int frame = 0; frame != 60; ++frame)
        device.render(draws);
    const double with = PixelColor(device.capture(draws), 8, 8)[0];
    Require(with < without * .95, "sun shafts must lower the exposure, " +
        std::to_string(without) + " to " + std::to_string(with));
    Require(!device.core.fatal_failed(), "sun shafts were fatal");
}

void TerrainBumpDoesNotShadowItself()
{
    ColorDevice device;
    const Pixel pixel;
    // The sun meets the ground at 30 degrees, and the bump faces the sun.
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {.866f, 0.f, .5f};
    scene.gloss = .4f;
    TerrainBumps bumps;
    bumps.fill({17.f / 255.f, .5f, 1.f});
    scene.normal = TerrainNormal(bumps, false);
    device.set_environment(scene);
    device.sun_shadow = SunShadow(scene);
    AddBumpedTerrain(device, scene, bumps, .1f, .1f);
    device.expect("sunlit terrain bump", pixel,
        r4::surface(scene, pixel.position(scene.depth)));
}

// The rain textures and the map of shelters. The textures are ready afterwards.
void SetRain(ColorDevice& device, const r4::Rain& rain)
{
    R5PreparedSampledImage volume;
    volume.width = volume.height = 4;
    volume.mip_levels = 1;
    volume.array_layers = static_cast<std::uint32_t>(rain.splashes.size());
    for (std::uint32_t layer = 0; layer != volume.array_layers; ++layer)
    {
        volume.subresources.push_back({.array_layer = layer, .width = 4, .height = 4,
            .data_offset = volume.data.size(), .data_size = 64});
        const auto [alpha, blue] = rain.splashes[layer];
        for (int texel = 0; texel != 16; ++texel)
        {
            for (const float channel : {.9f, .1f, blue, alpha})
                volume.data.push_back(Unorm(channel));
        }
    }
    device.images.water_splashes = device.core.reserve_sampled_image({
        .format = TextureFormat::Rgba8Unorm, .width = 1, .height = 1,
        .mip_levels = 1, .array_layers = volume.array_layers});
    // A frame before the texture arrives must be valid as well.
    device.render_image();
    Require(device.core.enqueue_sampled_image(device.images.water_splashes, std::move(volume)),
        "the volume was not queued");
    std::vector<std::array<float, 4>> rows;
    for (const auto& [red, green] : rain.flow)
        rows.push_back({red, green, .9f, .9f});
    device.images.water_flow = device.create_texture(rows);
    for (int frame = 0; !device.core.sampled_image_ready(device.images.water_splashes) ||
         !device.core.sampled_image_ready(device.images.water_flow); ++frame)
    {
        Require(frame != 500, "the rain textures did not arrive");
        device.render_image();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

// A horizontal roof of the level. Only static geometry shelters from the rain.
void AddRoof(ColorDevice& device, float left, float right, float height)
{
    const std::array<VertexPositionTexcoord, 4> vertices = {{
        {{left, height, -60.f}, {}}, {{right, height, -60.f}, {}},
        {{left, height, 60.f}, {}}, {{right, height, 60.f}, {}}}};
    static constexpr std::array<std::uint32_t, 12> indices = {0, 1, 2, 2, 1, 3, 2, 1, 0, 3, 1, 2};
    const MeshHandle mesh = device.core.create_static_mesh(make_static_mesh_data(
        vertices.data(), vertices.size(), indices.data(), indices.size()));
    Require(valid_handle_value(mesh), "the roof was not created");
    R5GameplayDrawInput roof = Device::draw(mesh.slot, device.draws.front().material_index);
    roof.index_count = indices.size();
    roof.flags = R5GameplayDrawShadowOnly | R5GameplayDrawLevel;
    device.draws.push_back(roof);
}

// A triangle of a grass model. The third texture coordinate is its stiffness.
MeshHandle CreateGrass(ColorDevice& device, const std::array<r4::Color, 3>& corners,
    const std::array<float, 3>& stiffness)
{
    std::array<VertexTree, 3> vertices = {};
    for (std::size_t corner = 0; corner != vertices.size(); ++corner)
    {
        std::ranges::copy(corners[corner], vertices[corner].position);
        vertices[corner].texcoord[2] =
            static_cast<std::int16_t>(std::lround(stiffness[corner] * 2048.f));
    }
    constexpr std::array<std::uint16_t, 6> indices = {0, 1, 2, 0, 2, 1};
    const MeshHandle mesh = device.core.create_static_mesh(make_typed_static_mesh_data(
        vertices.data(), vertices.size(), indices.data(), indices.size(), vertex_tree_layout()));
    Require(valid_handle_value(mesh), "the grass was not created");
    return mesh;
}

void GrassBladesMatchR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.hemi = 9.f / 15.f;
    scene.sun_direction = {.3f, -.8f, -.2f};
    device.set_environment(scene);
    const auto material = [&](const r4::Color& albedo) {
        return device.core.create_sampled_opaque_material(
            device.create_solid(albedo), {}, R4MaterialRecipe::AlphaTest).slot;
    };

    // deffer_detail_w_flat.vs for a turned, scaled and bent blade.
    const std::array<r4::Color, 3> corners = {{{-4.f, -3.f, .1f}, {5.f, -3.f, -.1f}, {0.f, 6.f, 0.f}}};
    constexpr std::array<float, 3> stiffness = {.25f, .5f, 1.f};
    const MeshHandle mesh = CreateGrass(device, corners, stiffness);
    constexpr float scale = .5f;
    const r4::Color base = {.05f, -.2f, .5f};
    // Rows of a rotation around y and then z.
    const float y = .06f, z = .3f;
    const r4::Color x_axis = {std::cos(y) * std::cos(z), std::cos(y) * std::sin(z), -std::sin(y)};
    const r4::Color y_axis = {-std::sin(z), std::cos(z), 0.f};
    const r4::Color z_axis = {x_axis[1] * y_axis[2] - x_axis[2] * y_axis[1],
        x_axis[2] * y_axis[0] - x_axis[0] * y_axis[2], x_axis[0] * y_axis[1] - x_axis[1] * y_axis[0]};
    const std::array<float, 4> wind = {.12f, 0.f, .02f, 0.f};
    const std::array<float, 4> wave = {.2f, .14f, .33f, 7.3f};
    std::array<r4::Color, 3> places = {};
    std::array<r4::Color, 3> normals = {};
    for (std::size_t corner = 0; corner != 3; ++corner)
    {
        const r4::Color& vertex = corners[corner];
        r4::Color& place = places[corner];
        for (std::size_t axis = 0; axis != 3; ++axis)
        {
            place[axis] = base[axis] + scale * (vertex[0] * x_axis[axis] +
                vertex[1] * y_axis[axis] + vertex[2] * z_axis[axis]);
        }
        // calc_cyclic and calc_xz_wave of shared/common.h.
        const float phase = r4::dot(place, {wave[0], wave[1], wave[2]}) + wave[3];
        const float f = 2.f * std::sqrt(2.f) * (phase - std::floor(phase)) - std::sqrt(2.f);
        const float bend = (place[1] - base[1]) * (f * f - 1.f) * stiffness[corner];
        place[0] += wind[0] * bend;
        place[2] += wind[2] * bend;
        const r4::Color radial = r4::normalize(
            {place[0] - base[0], place[1] - base[1] + .75f, place[2] - base[2]});
        for (std::size_t axis = 0; axis != 3; ++axis)
            normals[corner][axis] = std::lerp(radial[axis], vertex[axis], .25f);
    }
    device.grass_batches = {{mesh.slot, material(scene.albedo), 3, 1, wind, wave}};
    device.grass_blades = {r5_grass_blade(base, scale, x_axis, y_axis, scene.hemi, 0)};
    for (const Pixel& pixel : {Pixel{.x = 160, .y = 90}, Pixel{.x = 40, .y = 30},
             Pixel{.x = 250, .y = 60}})
    {
        const r4::Color at = pixel.position(0.f);
        const auto area = [](const r4::Color& a, const r4::Color& b, const r4::Color& c) {
            return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
        };
        const float whole = area(places[0], places[1], places[2]);
        const std::array<float, 3> weights = {area(at, places[1], places[2]) / whole,
            area(places[0], at, places[2]) / whole, area(places[0], places[1], at) / whole};
        Require(std::ranges::all_of(weights, [](float weight) { return weight > 0.f; }),
            "the blade does not cover the pixel");
        r4::Color position = {};
        scene.normal = {};
        for (std::size_t corner = 0; corner != 3; ++corner)
        {
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                position[axis] += weights[corner] * places[corner][axis];
                scene.normal[axis] += weights[corner] * normals[corner][axis];
            }
        }
        scene.normal = r4::normalize(scene.normal);
        device.expect("bent blade at " + std::to_string(pixel.x), pixel,
            r4::surface(scene, position));
    }

    // The same blade as a draw of its own. Only the sun shadow maps use such draws, so it
    // must cover the same pixels here, but it has other colors.
    const Image instanced = device.render_colors();
    R5GameplayDrawInput single = Device::draw(mesh.slot, device.grass_batches[0].material_index);
    for (std::size_t axis = 0; axis != 3; ++axis)
    {
        single.world[axis] = x_axis[axis] * scale;
        single.world[4 + axis] = y_axis[axis] * scale;
        single.world[8 + axis] = z_axis[axis] * scale;
        single.world[12 + axis] = base[axis];
    }
    single.previous_world = single.world;
    single.index_count = 6;
    single.family = R5GameplayShaderFamily::Detail;
    single.vegetation_color_scale = {wind[0], wind[1], wind[2], scene.hemi};
    single.vegetation_color_bias = wave;
    const auto batches = std::exchange(device.grass_batches, {});
    const auto blades = std::exchange(device.grass_blades, {});
    device.draws = {single};
    const Image separate = device.render_colors();
    int different = 0;
    int covered_pixels = 0;
    for (std::size_t index = 0; index != separate.pixels.size(); ++index)
    {
        const auto covered = [index](const Image& image) {
            const auto& color = image.pixels[index];
            return color[0] + color[1] + color[2] > .02f;
        };
        covered_pixels += covered(instanced);
        different += covered(separate) != covered(instanced);
    }
    // Pixels on the edges may differ, because the axes have 16 bits.
    Require(covered_pixels > 1000 && different < 10,
        std::to_string(different) + " pixels differ between both paths");

    // Every blade finds its batch, a batch without its mesh leaves the others in
    // place, and the scene hides what is behind it.
    device.draws.clear();
    const MeshHandle small = CreateGrass(
        device, {{{-.2f, -.2f, 0.f}, {.2f, -.2f, 0.f}, {0.f, .2f, 0.f}}}, {});
    const std::array<r4::Color, 3> colors = {{{.8f, .1f, .1f}, {.1f, .8f, .1f}, {.1f, .1f, .8f}}};
    device.grass_batches.clear();
    for (std::uint32_t batch = 0; batch != 3; ++batch)
    {
        device.grass_batches.push_back({batch == 1 ? 9999U : small.slot,
            material(colors[batch]), 3, 2, {}, {}});
        for (int blade = 0; blade != 2; ++blade)
        {
            device.grass_blades.push_back(r5_grass_blade({-.75f + .5f * batch + .25f * blade,
                blade * .5f, .5f}, 1.f, {1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, 1.f, batch));
        }
    }
    device.add_draw(device.core.create_sampled_opaque_material(
            device.create_solid({.8f, .1f, .1f})),
        .4f, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, 0,
        {{{.45f, .3f}, {.55f, .3f}, {.5f, .8f}}});
    for (int frame = 0; frame != 10; ++frame)
        device.render_colors();
    const Image field = device.render_colors();
    const auto strongest = [&](float x, float height) {
        const auto& color = field.at(static_cast<int>((x + 1.f) * 160.f),
            static_cast<int>((height + 1.f) * 90.f));
        const auto end = color.begin() + 3;
        return color[0] + color[1] + color[2] < .02f ? -1 :
            static_cast<int>(std::max_element(color.begin(), end) - color.begin());
    };
    Require(strongest(-.75f, 0.f) == 0 && strongest(-.5f, .5f) == 0 &&
            strongest(.25f, 0.f) == 2, "a blade has the material of another batch");
    Require(strongest(-.25f, 0.f) == -1 && strongest(0.f, .5f) == -1,
        "a batch without its mesh was drawn");
    Require(strongest(.5f, .5f) == 0, "the scene does not hide the grass behind it");
}

// Blades behind walls, beside the view and between the centers of the pixels are left out. The picture
// must stay the same in the wind, and when the camera moves and jumps.
void UnseenGrassIsLeftOut()
{
    ColorDevice device;
    constexpr int Width = 960;
    constexpr int Height = 540;
    device.window.pixel_extent = {Width, Height};
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated, "no new swapchain");
    device.publish_graph();
    device.set_environment(DaylightScene());
    look_along_z(device.frame, 1.6f, .9f);
    device.frame.resolution_and_inverse = {Width, Height, 1.f / Width, 1.f / Height};
    const TextureHandle texture = device.create_solid({.5f, .5f, .5f});
    const auto wall = device.core.create_sampled_opaque_material(texture);
    const auto grass = device.core.create_sampled_opaque_material(texture, {}, R4MaterialRecipe::AlphaTest);
    std::mt19937 random(29);
    const auto between = [&random](float low, float high) {
        return std::uniform_real_distribution<float>(low, high)(random);
    };
    // Reeds, a low leaf, and one that hangs below its root.
    const std::array<std::array<r4::Color, 3>, 3> shapes = {{
        {{{-.1f, 0.f, 0.f}, {.1f, 0.f, .05f}, {.05f, 2.4f, .1f}}},
        {{{-.4f, 0.f, -.3f}, {.4f, .1f, .3f}, {0.f, .5f, 0.f}}},
        {{{-.2f, -.4f, 0.f}, {.3f, -.1f, .2f}, {.1f, .7f, -.2f}}}}};
    std::array<MeshHandle, 3> meshes;
    for (std::size_t shape = 0; shape != shapes.size(); ++shape)
        meshes[shape] = CreateGrass(device, shapes[shape], {.0f, .2f, 1.f});
    for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
    {
        Require(frame != 500, "the texture did not arrive");
        device.render_image();
    }
    for (int frame = 0; frame != 8; ++frame)
        device.render_image();
    std::size_t left_out = 0, seen = 0;
    for (int scene = 0; scene != 4; ++scene)
    {
        device.draws.clear();
        device.triangles.clear();
        for (int thing = 0; thing != 24; ++thing)
        {
            const float x = between(-16.f, 16.f), z = between(4.f, 30.f), width = between(.5f, 5.f),
                top = between(-1.f, 2.5f);
            device.add_draw(wall, 1.f, 0xff000000u | random() % 0x1000000u, R5GameplayShaderFamily::RigidOpaque);
            const std::array<std::array<float, 3>, 3> corners = {
                {{x - width, -2.5f, z}, {x + width, -2.5f, z + between(-1.f, 1.f)}, {x, top + 2.f, z}}};
            for (std::size_t corner = 0; corner != 3; ++corner)
                std::ranges::copy(corners[corner], device.triangles.back()[corner].position.begin());
        }
        device.grass_batches.clear();
        device.grass_blades.clear();
        for (std::uint32_t batch = 0; batch != 6; ++batch)
        {
            const std::size_t shape = batch % shapes.size();
            // Not a multiple of the length of a run, and one batch with a few blades only.
            const std::uint32_t count = batch == 4 ? 5U : 1300U;
            R5SceneGrassBatch& added = device.grass_batches.emplace_back(meshes[shape].slot, grass.slot, 3U, count,
                std::array{between(-.4f, .4f), 0.f, between(-.4f, .4f), 0.f},
                std::array{between(.1f, 2.f), between(.1f, 2.f), between(.1f, 2.f), 0.f});
            // The box of the model stays unknown once.
            if (batch != 4)
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                {
                    const auto [low, high] = std::ranges::minmax(shapes[shape], {},
                        [axis](const r4::Color& corner) { return corner[axis]; });
                    added.box_low[axis] = low[axis];
                    added.box_high[axis] = high[axis];
                }
            }
            for (std::uint32_t blade = 0; blade != count; ++blade)
            {
                // Two blades at the same place, next to each other in the batch or in different runs.
                const std::uint32_t twin = batch % 2 == 0 ? 1U : 650U;
                if (batch != 4 && blade / twin % 2 == 1)
                {
                    R5GpuGrassBlade copy = device.grass_blades[device.grass_blades.size() - twin];
                    copy.hemi_and_batch ^= 0x7fU;
                    device.grass_blades.push_back(copy);
                    continue;
                }
                const float distance = between(0.f, 1.f), z = -2.f + 70.f * distance * distance;
                const float turn = between(0.f, 6.28f), lean = between(-.4f, .4f);
                const r4::Color y_axis = r4::normalize({lean, 1.f, between(-.4f, .4f)});
                r4::Color x_axis = {std::cos(turn), 0.f, std::sin(turn)};
                const float along = r4::dot(x_axis, y_axis);
                for (std::size_t axis = 0; axis != 3; ++axis)
                    x_axis[axis] -= along * y_axis[axis];
                device.grass_blades.push_back(r5_grass_blade({between(-2.f, 2.f) * (std::max(z, 0.f) + 3.f),
                    -2.2f + between(-.2f, .4f), z}, between(.2f, 1.2f), r4::normalize(x_axis), y_axis,
                    between(0.f, 1.f), batch));
            }
        }
        std::array<float, 3> camera = {0.f, 0.f, 0.f};
        for (int step = 0; step != 4; ++step)
        {
            for (float& axis : camera)
                axis += step == 2 ? between(-4.f, 4.f) : between(-.2f, .2f);
            for (R5SceneGrassBatch& batch : device.grass_batches)
                batch.wave[3] = .3f * static_cast<float>(step);
            // The camera moves by moving the scene.
            const auto blades = device.grass_blades;
            const auto walls = device.triangles;
            for (R5GpuGrassBlade& blade : device.grass_blades)
            {
                for (std::size_t axis = 0; axis != 3; ++axis)
                    blade.position[axis] -= camera[axis];
            }
            for (auto& triangle : device.triangles)
            {
                for (auto& vertex : triangle)
                {
                    for (std::size_t axis = 0; axis != 3; ++axis)
                        vertex.position[axis] -= camera[axis];
                }
            }
            std::array<std::vector<CapturedImage>, 4> frames;
            for (std::size_t variant = 0; variant != frames.size(); ++variant)
            {
                device.publish_graph(std::array{Shaders::Shipped, Shaders::WithoutGrassTest, Shaders::UnseenGrass,
                    Shaders::Shipped}[variant]);
                const auto batches = device.grass_batches;
                const auto kept = device.grass_blades;
                // The later one of two blades at the same place is seen if all keep their order. So the
                // picture must be the same without the earlier one.
                if (variant == 1)
                {
                    device.grass_blades.clear();
                    std::uint32_t first = 0;
                    for (std::uint32_t batch = 0; batch != batches.size(); ++batch)
                    {
                        const std::uint32_t twin = batch % 2 == 0 ? 1U : 650U;
                        const std::size_t before = device.grass_blades.size();
                        for (std::uint32_t blade = 0; blade != batches[batch].blade_count; ++blade)
                        {
                            if (batch == 4 || blade / twin % 2 == 1)
                                device.grass_blades.push_back(kept[first + blade]);
                        }
                        first += batches[batch].blade_count;
                        device.grass_batches[batch].blade_count =
                            static_cast<std::uint32_t>(device.grass_blades.size() - before);
                    }
                }
                if (variant == 3)
                {
                    device.grass_batches.clear();
                    device.grass_blades.clear();
                }
                // The walls are in the first part of the frame from the second one on.
                device.render_image();
                frames[variant] = CaptureFrame(device);
                device.grass_batches = batches;
                device.grass_blades = kept;
            }
            const std::string place = "scene " + std::to_string(scene) + ", step " + std::to_string(step);
            const auto different = [&](std::size_t left, std::size_t right, const char* source) {
                const std::vector<std::byte>& one = ImageOf(frames[left], source).bytes;
                const std::vector<std::byte>& other = ImageOf(frames[right], source).bytes;
                const std::size_t size = one.size() / (std::size_t{Width} * Height);
                std::size_t count = 0;
                for (std::size_t offset = 0; offset != one.size(); offset += size)
                    count += std::memcmp(one.data() + offset, other.data() + offset, size) != 0;
                return count;
            };
            for (const char* source : {"gameplay_near_solid_depth.depth", "gameplay_rigid.albedo",
                     "gameplay_rigid.normal", "gameplay_rigid.material", "gameplay_lighting.sceneColor"})
            {
                const std::size_t count = different(0, 1, source);
                Require(count == 0, place + ": " + std::to_string(count) + " pixels of " + source +
                    " change when grass is left out");
            }
            left_out += different(2, 3, "gameplay_near_solid_depth.depth");
            seen += different(0, 3, "gameplay_near_solid_depth.depth");
            device.grass_blades = blades;
            device.triangles = walls;
        }
    }
    Log.write("grass: " + std::to_string(seen) + " pixels show some, " + std::to_string(left_out) +
        " would show what is left out");
    Require(seen > 1'000'000 && left_out > 100'000, "the scenes do not test much");
}

// Drops that fall straight down, from 64 m above the camera to 64 m below.
constexpr std::array<float, 16> StraightRain = {
    1 / 40.f, 0, 0, 0,
    0, 0, 1 / 40.f, 0,
    0, -1 / 128.f, 0, .5f,
    0, 0, 0, 1};
constexpr std::array<float, 16> InverseStraightRain = {
    40, 0, 0, 0,
    0, 0, -128, 64,
    0, 40, 0, 0,
    0, 0, 0, 1};

// R4 has 1% to 100% of its drops, by the density of the rain.
void RainHasTheDropsOfR4()
{
    ColorDevice device;
    device.set_environment(DaylightScene());
    look_along_z(device.frame);
    device.frame.time_and_frame[1] = .05f;
    device.images.rain_texture = device.create_solid({1, 1, 1}, false, .06f);
    constexpr float Depth = 50;
    device.add_draw(device.core.create_sampled_opaque_material(device.create_solid({0, 0, 0})),
        Depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, 0,
        {{{-Depth, -Depth}, {3 * Depth, -Depth}, {-Depth, 3 * Depth}}});
    // The mean of a second of rain, after the frames that it takes to change.
    const auto brightness = [&](float density, float wind, int settle = 40, int frames = 20) {
        device.frame.rain_color_and_density = {1, 1, 1, density};
        device.frame.weather_wind[2] = wind;
        double sum = 0;
        for (int frame = -settle; frame != frames; ++frame)
        {
            const Image image = device.render_colors();
            for (const auto& pixel : image.pixels)
                sum += frame < 0 ? 0. : pixel[1];
        }
        return sum / frames / (Image::Width * Image::Height);
    };
    const double dry = brightness(0, 1);
    const double light = brightness(.1f, 1) - dry;
    const double calm = brightness(1, 0) - dry;
    const double storm = brightness(1, 1) - dry;
    // The drops of the storm fall to their end.
    const double after = brightness(.1f, 1, 0, 1) - dry;
    Log.write("rain: storm " + std::to_string(storm) + ", calm " + std::to_string(calm) + ", light " +
        std::to_string(light) + ", after the storm " + std::to_string(after));
    Require(storm > .02, "a storm is not visible");
    Require(calm > storm * .75, "rain in calm air has too few drops");
    // 11% of the drops, each half as long and half as bright.
    Require(light > storm * .01 && light < storm * .1, "light rain has a wrong number of drops");
    Require(after > storm * .15, "drops vanish when the rain gets lighter");

    // No drop falls through the ground, whatever its texture has in the alpha.
    device.frame.rain_view_projection = StraightRain;
    device.frame.inverse_rain_view_projection = InverseStraightRain;
    AddRoof(device, -60.f, 60.f, 3.f);
    device.draws.back().material_index = device.core.create_sampled_opaque_material(
        device.create_solid({.5f, .5f, .5f}, false, .2f)).slot;
    const double below = brightness(1, 1) - dry;
    Log.write("rain below the ground: " + std::to_string(below));
    Require(below < storm * .3, "rain falls through the ground");
}

// A splash has its own texture, and its color stays the same while it shrinks.
void RainSplashesMatchR4()
{
    ColorDevice device;
    device.set_environment(DaylightScene());
    look_along_z(device.frame);
    // The game turns the picture over like this. It decides what the front of a triangle is.
    for (std::size_t element = 0; element != 4; ++element)
    {
        device.frame.view_projection[4 + element] *= -1;
        device.frame.inverse_view_projection[element * 4 + 1] *= -1;
    }
    device.frame.time_and_frame[1] = .016f;
    device.frame.weather_wind[2] = 1;
    device.frame.rain_view_projection = StraightRain;
    device.frame.inverse_rain_view_projection = InverseStraightRain;
    // The streaks show nothing here.
    device.images.rain_texture = device.create_solid({1, 1, 1}, false, 0.f);
    device.images.rain_splash = device.create_solid({1, 1, 1}, false, .5f);
    constexpr float Depth = 50, Ground = -2;
    device.add_draw(device.core.create_sampled_opaque_material(device.create_solid({0, 0, 0})),
        Depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque, 0,
        {{{-Depth, -Depth}, {3 * Depth, -Depth}, {-Depth, 3 * Depth}}});
    AddRoof(device, -60.f, 60.f, Ground);
    // Flat, because each one is turned by another angle. Its upper side is the front.
    constexpr float Size = .2f;
    const std::array<VertexPositionTexcoord, 4> vertices = {{{{-Size, .1f, -Size}, {}},
        {{Size, .1f, -Size}, {}}, {{-Size, .1f, Size}, {}}, {{Size, .1f, Size}, {}}}};
    static constexpr std::array<std::uint32_t, 6> front = {0, 2, 3, 0, 3, 1};
    static constexpr std::array<std::uint32_t, 6> back = {0, 3, 2, 0, 1, 3};
    const auto lit = [&](const auto& indices, float density) {
        device.rain_splash = device.core.create_static_mesh(make_static_mesh_data(
            vertices.data(), vertices.size(), indices.data(), indices.size()));
        device.rain_splash_indices = static_cast<std::uint32_t>(indices.size());
        device.frame.rain_color_and_density = {1, 1, 1, density};
        std::map<int, int> colors;
        for (int frame = -80; frame != 20; ++frame)
        {
            const Image image = device.render_colors();
            for (const auto& pixel : image.pixels)
            {
                const int color = static_cast<int>(std::lround(pixel[1] * 255));
                if (frame >= 0 && color > 20)
                    ++colors[color];
            }
        }
        return colors;
    };
    const auto count = [](const std::map<int, int>& colors, int low, int high) {
        int result = 0;
        for (const auto& [color, pixels] : colors)
            result += color >= low && color <= high ? pixels : 0;
        return result;
    };
    for (const float density : {1.f, .5f})
    {
        const std::map<int, int> colors = lit(front, density);
        const int all = count(colors, 0, 255);
        // White with the alpha of the texture, by the visual density of R4.
        const int alpha = static_cast<int>(std::lround(255 * .5f * (density * .5f + .5f)));
        const int single = count(colors, alpha - 3, alpha + 6);
        Log.write("splashes in rain " + std::to_string(density) + ": " + std::to_string(all) +
            " pixels, " + std::to_string(single) + " with the color of one splash");
        Require(all > 2000, "rain makes no splashes");
        Require(single > all / 2, "a splash has another color than in R4");
    }
    Require(count(lit(back, 1), 0, 255) == 0, "R4 does not draw the back of a splash");
}

void WetSurfacesMatchR4()
{
    ColorDevice device;
    r4::Rain rain;
    for (std::size_t slice = 0; slice != rain.splashes.size(); ++slice)
        rain.splashes[slice] = {slice % 4 < 2 ? .56f : .47f, slice % 8 < 4 ? .46f : .58f};
    rain.flow = {{{.5f, .5f}, {.8f, .3f}, {.55f, .7f}, {.2f, .45f}}};
    device.set_environment(DaylightScene());
    device.set_surface(DaylightScene());
    SetRain(device, rain);
    // The alpha of a solid texture is not a hole. Terrain has its sky light there.
    const TextureHandle clear = device.create_solid({.5f, .5f, .5f}, false, .2f);
    const auto hill = device.core.create_sampled_opaque_material(clear);
    const auto net = device.core.create_sampled_opaque_material(clear, {}, R4MaterialRecipe::AlphaTest);

    const auto setup = [&](r4::Scene& scene, float depth, std::uint32_t packed_normal) {
        const auto axis = [&](int shift) {
            return static_cast<float>(packed_normal >> shift & 255u) / 255.f * 2.f - 1.f;
        };
        scene.normal = r4::normalize({axis(0), axis(8), axis(16)});
        scene.depth = depth;
        scene.hemi = 1.f;
        scene.rain = rain.density;
        const R5GameplayEnvironmentImages loaded = device.images;
        device.set_environment(scene);
        look_along_z(device.frame);
        device.frame.time_and_frame[0] = rain.time;
        device.wet = {.rain_density = rain.density, .field_of_view = 1.5707963f};
        device.wet_map.clear();
        device.images.water_splashes = loaded.water_splashes;
        device.images.water_flow = loaded.water_flow;
        device.draws.clear();
        device.add_draw(device.core.create_sampled_opaque_material(
                device.create_solid(scene.albedo)),
            depth, packed_normal, R5GameplayShaderFamily::RigidOpaque, 0,
            {{{-depth, -depth}, {3.f * depth, -depth}, {-depth, 3.f * depth}}});
    };
    // A frame draws one cell of the map.
    const auto draw_map = [&device] {
        for (int frame = 0; frame != R5WetMap::Cells * R5WetMap::Cells; ++frame)
            device.render_image();
    };
    const auto check = [&](const std::string& name, float depth, std::uint32_t packed_normal,
                           const std::function<void()>& add = {}) {
        r4::Scene scene = DaylightScene();
        setup(scene, depth, packed_normal);
        if (add)
            add();
        draw_map();
        const Pixel pixel{.x = 200, .y = 60};
        const r4::Color ndc = pixel.position(depth);
        const r4::Color position = {ndc[0] * depth, ndc[1] * depth, depth};
        if (rain.density > 0.f)
            r4::make_wet(scene, position, depth, rain);
        device.expect(name, pixel, r4::surface(scene, position));
    };
    constexpr std::uint32_t up = 0xff80ff80u;
    constexpr std::uint32_t slope = 0xff20c0b0u;
    constexpr std::uint32_t wall = 0xff108060u;
    constexpr std::uint32_t ceiling = 0xff800080u;
    for (const float density : {1.f, .4f})
    {
        rain.density = density;
        const std::string name = " in rain " + std::to_string(density);
        rain.time = 3.f / 16.f;
        check("ground" + name, 4.f, up);
        rain.time = 7.98f;
        check("slope" + name, 4.f, slope);
        rain.time = 21.4f;
        check("wall" + name, 4.f, wall);
        check("ceiling" + name, 4.f, ceiling);
        check("ground in the middle distance" + name, 12.f, slope);
        check("ground far away" + name, 26.f, slope);
        check("a weapon" + name, .5f, slope);
        // Drops hit the roof 3 m above.
        rain.open = 0.f;
        check("ground below a roof" + name, 4.f, slope,
            [&] { AddRoof(device, -60.f, 60.f, 6.f); });
        check("ground below a hill" + name, 4.f, slope, [&] {
            AddRoof(device, -60.f, 60.f, 6.f);
            device.draws.back().material_index = hill.slot;
        });
        rain.open = 1.f;
        check("ground below a net" + name, 4.f, slope, [&] {
            AddRoof(device, -60.f, 60.f, 6.f);
            device.draws.back().material_index = net.slot;
        });
        // R4 draws no objects into this map, only the level.
        check("ground below an object" + name, 4.f, slope, [&] {
            AddRoof(device, -60.f, 60.f, 6.f);
            device.draws.back().flags &= ~R5GameplayDrawLevel;
        });
        // The bias of 0.3 m keeps the ground itself from being its own shelter.
        const float height = Pixel{.x = 200, .y = 60}.position(0.f)[1] * 4.f;
        check("ground below a thin layer" + name, 4.f, slope,
            [&] { AddRoof(device, -60.f, 60.f, height + .2f); });
        // A lamp just behind a wall, in reach of normals that drops tilt. Its maps are
        // not drawn, and the wall is in its way.
        for (const auto& [x, y] : {std::array{1.f, 0.f}, {-1.f, 0.f}, {0.f, 1.f}, {0.f, -1.f}})
        {
            check("wall before a lamp" + name, 4.f, PackedTowardCamera, [&] {
                const r4::Color at = Pixel{.x = 200, .y = 60}.position(0.f);
                FrameLight lamp;
                lamp.type = FrameLightType::Point;
                lamp.position[0] = at[0] * 4.f + x;
                lamp.position[1] = at[1] * 4.f + y;
                lamp.position[2] = 4.02f;
                lamp.range = 3.f;
                AddShadowedLight(device, lamp, r4_point_shadow_faces(lamp), 0);
            });
            device.local_shadows.clear();
            device.shadow_maps = 0;
        }
        rain.open = 0.f;
        check("ground close below a shelter" + name, 4.f, slope,
            [&] { AddRoof(device, -60.f, 60.f, height + .4f); });
        rain.open = 1.f;
    }
    // Everything is set up for rain, but it does not rain.
    rain.density = 0.f;
    check("dry ground", 4.f, slope);

    // The edge of a shelter is uneven: R4 looks up to four texels to each side.
    rain.density = 1.f;
    r4::Scene scene = DaylightScene();
    setup(scene, 10.f, up);
    AddRoof(device, -60.f, 0.f, 20.f);
    // The texture of the ground arrives some frames later.
    const Pixel sheltered{.x = 4, .y = 90};
    const r4::Color ndc = sheltered.position(10.f);
    const r4::Color position = {ndc[0] * 10.f, ndc[1] * 10.f, 10.f};
    r4::Scene dry_scene = scene;
    rain.open = 0.f;
    r4::make_wet(dry_scene, position, 10.f, rain);
    device.expect("ground beside the edge of a shelter", sheltered, r4::surface(dry_scene, position));
    const Image image = device.render_colors();
    const float reach = device.frame.wet_surfaces[2] + R5WetMap::CellExtent / 128.f;
    const float dry = image.at(4, 90)[0];
    const float wet = image.at(Image::Width - 5, 90)[0];
    Require(wet < dry - .05f, "the shelter does not show");
    int between = 0;
    for (int x = 0; x != Image::Width; ++x)
    {
        const float position = Pixel{.x = static_cast<std::uint32_t>(x)}.position(0.f)[0] * 10.f;
        const float color = image.at(x, 90)[0];
        if (std::abs(position) > reach)
        {
            Require(std::abs(color - (position < 0.f ? dry : wet)) < .02f,
                "the blur of the shelter reaches too far");
        }
        else
            between += color < dry - .02f && color > wet + .02f;
    }
    Require(between > 5, "the edge of the shelter is a straight line");

    // After a jump of the camera, the old contents of a cell do not count.
    const auto roof = device.draws.back();
    device.draws.pop_back();
    device.wet_map.clear();
    Require(std::abs(device.render_colors().at(4, 90)[0] - wet) < .02f,
        "a cell shows the roof of another place");
    device.draws.push_back(roof);
    draw_map();

    // The cells stay when nothing is drawn, until each one gets its turn again.
    device.draws.pop_back();
    const auto dry_pixels = [&](const Image& picture) {
        return std::ranges::count_if(std::views::iota(0, int{Image::Width}),
            [&](int x) { return std::abs(picture.at(x, 90)[0] - dry) < .02f; });
    };
    const auto before = dry_pixels(image);
    Require(dry_pixels(device.render_colors()) == before, "a cell of the map was lost");
    for (std::uint32_t frame = 0; frame != 17 * R5WetMap::RefreshInterval; ++frame)
        device.render_image();
    Require(before > 100 && dry_pixels(device.render_colors()) == 0,
        "the map still shows a roof that is gone");
}

// The renderer collects casters by volume, because most of them can be outside the
// camera view. This one is behind the camera.
void CastersBehindTheCameraShadowVisibleGround()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.sun_direction = {0.f, -.6f, .8f};
    scene.normal = TowardCamera;
    scene.hemi = 1.f;
    device.set_environment(scene);
    device.add_draw(device.core.create_sampled_opaque_material(
            device.create_solid(scene.albedo)),
        scene.depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
    device.sun_shadow = SunShadow(scene);
    const r4::Color receiver = pixel.position(scene.depth);
    device.expect("sunlit ground", pixel, r4::surface(scene, receiver));

    // Two meters back toward the sun.
    const std::array<float, 3> center = {
        receiver[0], receiver[1] + 1.2f, receiver[2] - 1.6f};
    Require(center[2] < 0.f, "the caster is not behind the camera");
    R5SunCasterVolume volume;
    Require(build_r5_sun_caster_volume(
                SunView(scene), default_r5_sun_cascade_settings(), volume),
        "the caster volume was not built");
    const auto collected = [&volume](const std::array<float, 3>& point) {
        return std::all_of(volume.planes.begin(), volume.planes.begin() + volume.plane_count,
            [&point](const std::array<float, 4>& plane) {
                return plane[0] * point[0] + plane[1] * point[1] + plane[2] * point[2] +
                    plane[3] <= 0.f;
            });
    };
    Require(collected(center), "the caster behind the camera was not collected");
    Require(!collected({receiver[0], receiver[1] - 60.f, receiver[2] + 80.f - 100.f}),
        "geometry that shadows nothing visible was collected");

    std::array<R5CanonicalVertex, 3>& triangle = device.triangles.emplace_back();
    triangle[0].position = {center[0] - 1.f, center[1], center[2] - 1.f};
    triangle[1].position = {center[0] + 1.f, center[1], center[2] - 1.f};
    triangle[2].position = {center[0], center[1], center[2] + 1.f};
    static constexpr std::array<std::uint32_t, 3> indices = {0, 1, 2};
    R5GameplayDrawInput caster = device.draws.front();
    caster.dynamic_canonical_vertices = triangle;
    caster.dynamic_indices = indices;
    caster.index_count = 3;
    caster.flags = R5GameplayDrawShadowOnly;
    caster.bounding_sphere = {center[0], center[1], center[2], 1.5f};
    device.draws.push_back(caster);
    r4::Scene shaded = scene;
    shaded.sun_color = {};
    device.expect("ground in the shadow of a caster behind the camera", pixel,
        r4::surface(shaded, receiver));
}

// poissonDisk of R4 shadow.h.
constexpr std::array<std::array<double, 2>, 32> PoissonDisk = {{{0.0617981, 0.07294159}, {0.6470215, 0.7474022}, {-0.5987766, -0.7512833}, {-0.693034, 0.6913887},
    {0.6987045, -0.6843052}, {-0.9402866, 0.04474335}, {0.8934509, 0.07369385}, {0.1592735, -0.9686295},
    {-0.05664673, 0.995282}, {-0.1203411, -0.1301079}, {0.1741608, -0.1682285}, {-0.09369049, 0.3196758},
    {0.185363, 0.3213367}, {-0.1493771, -0.3147511}, {0.4452095, 0.2580113}, {-0.1080467, -0.5329178},
    {0.1604507, 0.5460774}, {-0.4037193, -0.2611179}, {0.5947998, -0.2146744}, {0.3276062, 0.9244621},
    {-0.6518704, -0.2503952}, {-0.3580975, 0.2806469}, {0.8587891, 0.4838005}, {-0.1596546, -0.8791054},
    {-0.3096867, 0.5588146}, {-0.5128918, 0.1448544}, {0.8581337, -0.424046}, {0.1562584, -0.5610626},
    {-0.7647934, 0.2709858}, {-0.3090832, 0.9020988}, {0.3935608, 0.4609676}, {0.3929337, -0.5010948}}};

// The edge of a shadow at every r2_sun_quality, against shadow_pcss and sample_hw_pcf of
// R4 shadow.h in the first map of R5. The map is computed here, too: the edge runs along
// its columns, and everything beyond the edge lies in the shadow.
void SunShadowsFollowTheQuality()
{
    using enum R5SunQuality;
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_direction = {.6f, 0.f, .8f};
    scene.hemi = 1.f;
    const auto material = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    // Coordinates in the light: to the right in its maps, and away from the sun.
    const auto right = [](double x, double z) { return .8 * x - .6 * z; };
    const auto forward = [](double x, double z) { return .6 * x + .8 * z; };
    const double edge = right(0, scene.depth);
    double soft_width = 0;

    for (const auto& [name, quality, distance] : {std::tuple{"low", Low, 1.}, {"medium", Medium, 1.}, {"medium, far caster", Medium, 12.},
             {"high", High, 1.}, {"high, far caster", High, 12.}, {"ultra", Ultra, 12.},
             {"extreme", Extreme, 12.}})
    {
        const R5SunQualitySettings settings = r5_sun_quality(quality, 2048);
        if (device.core.set_sun_shadow_sizes(settings.resolutions))
            device.publish_graph();
        device.set_environment(scene);
        device.sun_shadow = SunShadow(scene, .66f, settings);
        device.draws.clear();
        device.triangles.clear();
        device.add_draw(material, scene.depth, PackedTowardCamera,
            R5GameplayShaderFamily::RigidOpaque);
        // A large plate across the light, "distance" before the ground.
        const double plate = forward(0, scene.depth) - distance;
        for (const bool upper : {false, true})
        {
            const auto corner = [&](double across, double up) {
                return std::array<float, 3>{static_cast<float>(.8 * across + .6 * plate),
                    static_cast<float>(up), static_cast<float>(-.6 * across + .8 * plate)};
            };
            std::array<R5CanonicalVertex, 3>& triangle = device.triangles.emplace_back();
            triangle[0].position = corner(edge, upper ? 9 : -9);
            triangle[1].position = corner(edge + 9, upper ? 9 : -9);
            triangle[2].position = upper ? corner(edge + 9, -9) : corner(edge, 9);
            static constexpr std::array<std::uint32_t, 6> both = {0, 1, 2, 0, 2, 1};
            R5GameplayDrawInput caster = device.draws.front();
            caster.dynamic_canonical_vertices = triangle;
            caster.dynamic_indices = both;
            caster.flags = R5GameplayDrawShadowOnly;
            device.draws.push_back(caster);
        }

        const double size = settings.resolutions[0];
        const auto& matrix = device.sun_shadow.view_projection[0];
        const auto column = [&](double across) {
            return ((across * matrix[0] / .8 + matrix[3]) * .5 + .5) * size;
        };
        const auto map_depth = [&](double along) { return along * matrix[8] / .6 + matrix[11]; };
        const double first_dark = std::ceil(column(edge) - .5);
        const auto dark = [&](double index) { return index >= first_dark ? 1. : 0.; };
        const auto between = [&](double position) {
            const double low = std::floor(position - .5), share = position - .5 - low;
            return 1 - std::lerp(dark(low), dark(low + 1), share);
        };
        const double offset = device.sun_shadow.normal_offsets[0] * .6;
        const auto visibility = [&](double x) {
            // The normal is -z.
            const double z = scene.depth - offset;
            const double position = column(right(x, z));
            const double depth = map_depth(forward(x, z)) + device.sun_shadow.depth_bias[0];
            const double center = std::floor(position);
            if (quality == Low)
                return between(position);
            const double reach = 5. / 2048 * 20 * device.sun_shadow.inverse_extents[0];
            const double largest = std::max(std::ceil(reach * size - .51), 1.);
            // The offset along the normal fits a filter that reaches two texels.
            const double more = 2 / 1.5 - 1;
            const double moved = position +
                (column(right(x, z)) - column(right(x, scene.depth))) * more;
            const double lifted = depth +
                (map_depth(forward(x, z)) - map_depth(forward(x, scene.depth))) * more;
            double blockers = 0;
            for (double texel = -largest; texel <= largest + 1; ++texel)
                blockers += dark(std::floor(moved - .5) + texel);
            if (blockers == 0 || blockers == 2 * largest + 2)
                return blockers == 0 ? 1. : 0.;
            const double blocker = map_depth(plate);
            const double softness = std::min((lifted - blocker) * 150 / blocker, 1.);
            const double radius = std::max(largest * softness * softness, 1.) / size;
            double sum = 0;
            for (std::uint32_t tap = 0; tap != settings.filter; ++tap)
                sum += between(moved + PoissonDisk[tap][0] * radius * size);
            return sum / settings.filter;
        };

        int wrong = 0, partly = 0;
        const Image image = [&] {
            for (int frame = 0; frame != 3; ++frame)
                device.render_colors();
            return device.render_colors();
        }();
        for (std::uint32_t x = 60; x != 260; ++x)
        {
            const Pixel pixel{x, 90};
            const r4::Color position = pixel.position(scene.depth);
            const double lit = visibility(position[0]);
            partly += lit > .02 && lit < .98;
            r4::Scene shaded = scene;
            for (float& channel : shaded.sun_color)
                channel *= static_cast<float>(lit);
            const r4::Color expected = r4::surface(shaded, position);
            const auto& actual = image.at(static_cast<int>(x), 90);
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                if (std::abs(actual[channel] - expected[channel]) * 255 > 2.1)
                {
                    ++wrong;
                    break;
                }
            }
        }
        const std::string text = std::string(name) + ": " + std::to_string(partly) +
            " pixels of the edge, " + std::to_string(wrong) + " are wrong";
        Log.write(text);
        // A pixel whose center lies on the border of a texel can fall on either side.
        Require(partly > 1 && wrong <= 2, text);
        if (quality == High)
            Require(std::exchange(soft_width, partly) < partly, "a far caster must blur the edge");
    }
    Require(!device.core.fatal_failed(), "the sun qualities were fatal");
}

// r__tf_aniso and r__tf_mipbias select the mip of a texture. Each mip of this one
// has its own color.
void TextureFilterFollowsTheSettings()
{
    Device device;
    device.frame_setup = [](R5GpuFrameData& frame) {
        look_along_z(frame);
        frame.environment_ambient = {1, 1, 1, 1};
    };
    constexpr std::array<std::array<std::uint8_t, 4>, 7> Colors = {{{250, 20, 20, 255},
        {20, 250, 20, 255}, {20, 20, 250, 255}, {250, 250, 20, 255}, {20, 250, 250, 255},
        {250, 20, 250, 255}, {250, 250, 250, 255}}};
    constexpr std::uint32_t Size = 64;
    R5PreparedSampledImage image;
    image.width = image.height = Size;
    image.mip_levels = Colors.size();
    image.array_layers = 1;
    for (std::uint32_t mip = 0; mip != Colors.size(); ++mip)
    {
        const std::uint32_t size = Size >> mip;
        image.subresources.push_back({.mip_level = mip, .width = size, .height = size,
            .data_offset = image.data.size(), .data_size = std::size_t{4} * size * size});
        for (std::uint32_t texel = 0; texel != size * size; ++texel)
        {
            for (const std::uint8_t channel : Colors[mip])
                image.data.push_back(std::byte{channel});
        }
    }
    const TextureHandle texture = device.core.reserve_sampled_image(
        {.format = TextureFormat::Rgba8Unorm, .width = Size, .height = Size,
            .mip_levels = image.mip_levels, .array_layers = 1});
    Require(device.core.enqueue_sampled_image(texture, std::move(image)),
        "texture upload was not queued");
    const std::uint32_t material = device.create_material(texture).slot;
    const std::vector<std::uint32_t> plain = device.create_color_materials(
        {Colors[0], Colors[1], Colors[2], Colors[3]});
    Require(device.core.sampled_image_ready(texture), "the texture did not arrive");

    // Texels for each pixel, across and down.
    const auto check = [&](const std::string& name, float across, float down, float anisotropy,
                           float bias, std::size_t mip) {
        if (device.core.set_texture_filter(anisotropy, bias))
            device.publish_graph();
        Quad wall = quad(-1, -1, 1, 1, 2, 0xff80ff80, 0);
        for (std::size_t corner = 0; corner != 4; ++corner)
        {
            wall.vertices[corner].uv0 = {corner % 2 ? across * 320 / Size : 0.f,
                corner / 2 ? down * 180 / Size : 0.f};
        }
        const Color expected =
            PixelColor(device.capture(std::array{opaque(wall, plain[mip])}), 160, 90);
        RequirePixel(device.capture(std::array{opaque(wall, material)}), 160, 90, expected, name);
    };
    check("standard", 4, 4, 8, 0, 2);
    check("smaller mip", 4, 4, 8, 1, 3);
    check("larger mip", 4, 4, 8, -1, 1);
    check("standard again", 4, 4, 8, 0, 2);
    check("flat view with anisotropy", 4, 1, 8, 0, 0);
    check("flat view without anisotropy", 4, 1, 1, 0, 2);
    Require(!device.core.fatal_failed(), "the texture filter was fatal");
}

// def_aref of common_defines.h. Smaller mips blend the edges of leaves, so a lower
// threshold makes trees and fences thicker in the distance.
void CutoutsUseTheThresholdOfR4()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene ground = DaylightScene();
    ground.normal = TowardCamera;
    ground.sun_direction = {.707f, 0.f, .707f};
    ground.hemi = 1.f;
    r4::Scene leaf = ground;
    leaf.albedo = {.1f, .5f, .3f};
    const auto material = [&](const r4::Color& albedo, float alpha, R4MaterialRecipe recipe) {
        return device.core.create_sampled_opaque_material(
            device.create_solid(albedo, false, alpha), {}, recipe);
    };
    const r4::Color position = pixel.position(ground.depth);
    const auto draw_ground = [&] {
        device.set_environment(ground);
        device.draws.clear();
        device.add_draw(material(ground.albedo, 1.f, R4MaterialRecipe::Opaque), ground.depth,
            PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
    };
    using enum R5GameplayShaderFamily;
    for (const auto& [name, recipe, family] : {
             std::tuple{"wall", R4MaterialRecipe::AlphaTest, RigidOpaque},
             std::tuple{"model", R4MaterialRecipe::AlphaTest, SkinnedOpaque},
             std::tuple{"tree", R4MaterialRecipe::TreeStaticBlend, Tree}})
    {
        for (const int alpha : {199, 200})
        {
            draw_ground();
            leaf.depth = ground.depth - .01f;
            // Trees that bend would take their normal from the position.
            device.add_draw(material(leaf.albedo, alpha / 255.f, recipe), leaf.depth,
                PackedTowardCamera, family, family == Tree ? R5GameplayDrawTreeStatic : 0);
            device.draws.back().vegetation_color_scale[3] = 1.f;
            const bool visible = alpha == 200;
            device.expect(std::string(name) + " with alpha " + std::to_string(alpha), pixel,
                r4::surface(visible ? leaf : ground,
                    pixel.position(visible ? leaf.depth : ground.depth)));
        }
    }

    // shadow_direct_base_aref.ps, for a leaf between the sun and the ground.
    for (const int alpha : {199, 200})
    {
        draw_ground();
        device.sun_shadow = SunShadow(ground);
        device.add_draw(material(leaf.albedo, alpha / 255.f, R4MaterialRecipe::AlphaTest), .3f,
            PackedTowardCamera, RigidOpaque);
        device.triangles.back()[0].position = {-.45f, -1.f, .3f};
        device.triangles.back()[1].position = {-.05f, -1.f, .3f};
        device.triangles.back()[2].position = {-.25f, 3.f, .3f};
        r4::Scene shaded = ground;
        if (alpha == 200)
            shaded.sun_color = {};
        device.expect("shadow with alpha " + std::to_string(alpha), pixel,
            r4::surface(shaded, position));
    }

    // R4 filters it without anisotropy: a leaf that is only solid in its largest mip,
    // squeezed in one direction, lets the sun through.
    R5PreparedSampledImage image;
    image.width = image.height = 64;
    image.mip_levels = 7;
    image.array_layers = 1;
    for (std::uint32_t mip = 0; mip != image.mip_levels; ++mip)
    {
        const std::uint32_t size = image.width >> mip;
        image.subresources.push_back({.mip_level = mip, .width = size, .height = size,
            .data_offset = image.data.size(), .data_size = std::size_t{4} * size * size});
        image.data.resize(image.data.size() + std::size_t{4} * size * size,
            std::byte(mip == 0 ? 255 : 0));
    }
    const TextureHandle texture = device.core.reserve_sampled_image({
        .format = TextureFormat::Rgba8Unorm, .width = image.width, .height = image.height,
        .mip_levels = image.mip_levels, .array_layers = 1});
    Require(device.core.enqueue_sampled_image(texture, std::move(image)),
        "the leaf was not queued");
    const auto squeezed = device.core.create_sampled_opaque_material(
        texture, {}, R4MaterialRecipe::AlphaTest);
    for (int frame = 0; !device.core.sampled_image_ready(texture); ++frame)
    {
        Require(frame != 500, "the leaf did not arrive");
        device.render_image();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    for (const float repeat : {0.f, 1.f})
    {
        draw_ground();
        device.add_draw(squeezed, .3f, PackedTowardCamera, RigidOpaque);
        device.triangles.back()[0] = {.position = {-.45f, -1.f, .3f}, .uv0 = {0.f, 0.f}};
        device.triangles.back()[1] = {.position = {-.05f, -1.f, .3f}, .uv0 = {repeat, 0.f}};
        device.triangles.back()[2] = {.position = {-.25f, 3.f, .3f}, .uv0 = {repeat / 2, 0.f}};
        r4::Scene shaded = ground;
        if (repeat == 0.f)
            shaded.sun_color = {};
        device.expect("shadow of a leaf with " + std::to_string(repeat) + " repeats", pixel,
            r4::surface(shaded, position));
    }
}

void GrassMatchesR4()
{
    ColorDevice device;
    const Pixel pixel;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.sun_direction = {.707f, 0.f, .707f};
    scene.hemi = 1.f;
    device.set_environment(scene);
    const auto opaque = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo));
    const auto grass = device.core.create_sampled_opaque_material(
        device.create_solid(scene.albedo), {}, R4MaterialRecipe::AlphaTest);

    // A blade between the sun and the ground, beside the pixel. R4 draws it
    // into the sun shadow map only with r__enable_grass_shadow.
    device.sun_shadow = SunShadow(scene);
    device.add_draw(opaque, scene.depth, PackedTowardCamera,
        R5GameplayShaderFamily::RigidOpaque);
    device.add_draw(grass, .3f, PackedTowardCamera, R5GameplayShaderFamily::Detail);
    device.triangles.back()[0].position = {-.45f, -1.f, .3f};
    device.triangles.back()[1].position = {-.05f, -1.f, .3f};
    device.triangles.back()[2].position = {-.25f, 3.f, .3f};
    const r4::Color position = pixel.position(scene.depth);
    r4::Scene shadowed = scene;
    shadowed.sun_color = {};
    device.sun_shadow.settings[1] = 1;
    device.expect("ground with grass shadows", pixel, r4::surface(shadowed, position));
    device.sun_shadow.settings[1] = 0;
    device.expect("ground without grass shadows", pixel, r4::surface(scene, position));
}

// A surface whose vertices have up to this number of bones, as vertBoned1W to
// vertBoned4W of the model files.
std::vector<R5GpuSkinnedVertex> SkinnedSurface(int bones, unsigned seed)
{
    std::mt19937 random(seed);
    const auto number = [&](float from, float to) {
        return from + (to - from) * static_cast<float>(random() % 4096) / 4095.f; };
    const auto direction = [&] {
        std::array<float, 3> axis = {number(-1, 1), number(-1, 1), number(-1, 1)};
        const float length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        std::uint32_t packed = 0;
        for (std::size_t index = 0; index != 3; ++index)
            packed |= static_cast<std::uint32_t>(
                (axis[index] / std::max(length, .01f) * .5f + .5f) * 1023.f + .5f) << (10 * index);
        return packed;
    };
    // Not a multiple of the 64 vertices that one group of the shader moves.
    std::vector<R5GpuSkinnedVertex> vertices(150);
    std::array<float, 3> center = {};
    for (std::size_t index = 0; index != vertices.size(); ++index)
    {
        if (index % 3 == 0)
            center = {number(-.8f, .8f), number(-.8f, .8f), number(.2f, .8f)};
        R5GpuSkinnedVertex& vertex = vertices[index];
        vertex.position = {center[0] + number(-.3f, .3f), center[1] + number(-.3f, .3f),
            center[2] + number(-.05f, .05f)};
        vertex.uv0 = {number(0, 1), number(0, 1)};
        vertex.normal = direction();
        vertex.tangent = direction();
        vertex.binormal = direction();
        for (std::uint8_t& bone : vertex.bones)
            bone = static_cast<std::uint8_t>(random() % 5);
        // Some weights add up to more than 1, as in stock models.
        const int total = bones == 1 ? 0 : static_cast<int>(number(60, 262));
        for (int influence = 0; influence != bones - 1; ++influence)
            vertex.weights[influence] = static_cast<std::uint8_t>(std::min(255, total / (bones - 1)));
    }
    return vertices;
}

// Four bones, and a hidden one, which has no size.
std::vector<R5GpuSkinMatrix> SkinnedPose(float time)
{
    std::vector<R5GpuSkinMatrix> bones;
    for (int bone = 0; bone != 4; ++bone)
    {
        const float angle = time * static_cast<float>(bone - 1) * .4f;
        const float scale = bone == 3 ? 1.2f : 1.f;
        const float cosine = std::cos(angle) * scale, sine = std::sin(angle) * scale;
        bones.push_back({{cosine, -sine, 0.f, .1f * static_cast<float>(bone) * time},
            {sine, cosine, 0.f, -.05f * static_cast<float>(bone)}, {0.f, 0.f, 1.f, .02f}});
    }
    bones.push_back({{0, 0, 0, .3f}, {0, 0, 0, .2f}, {0, 0, 0, .5f}});
    return bones;
}

// skin.h of R4: the vertex moves with each bone, and the results are mixed.
R5CanonicalVertex SkinAsInR4(
    const R5GpuSkinnedVertex& source, std::span<const R5GpuSkinMatrix> bones)
{
    const auto mix = [&](const std::array<float, 3>& vector, float w) {
        std::array<double, 3> result = {};
        double rest = 1.;
        for (std::size_t influence = 0; influence != 4; ++influence)
        {
            const double weight = influence == 3 ? rest : source.weights[influence] / 255.;
            rest -= weight;
            const R5GpuSkinMatrix& bone = bones[source.bones[influence]];
            const std::array rows = {&bone.row0, &bone.row1, &bone.row2};
            for (std::size_t axis = 0; axis != 3; ++axis)
            {
                const std::array<float, 4>& row = *rows[axis];
                result[axis] += weight * (double{row[0]} * vector[0] + double{row[1]} * vector[1] +
                    double{row[2]} * vector[2] + double{row[3]} * w);
            }
        }
        return result;
    };
    const auto direction = [&](std::uint32_t packed, const std::array<double, 3>& hidden) {
        std::array<float, 3> axis = {};
        for (std::size_t index = 0; index != 3; ++index)
            axis[index] = static_cast<float>(packed >> (10 * index) & 1023U) * (2.f / 1023.f) - 1.f;
        std::array<double, 3> moved = mix(axis, 0.f);
        const double length =
            std::sqrt(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2]);
        std::uint32_t result = 0;
        for (std::size_t index = 0; index != 3; ++index)
        {
            const double value = length > 1e-6 ? moved[index] / length : hidden[index];
            result |= static_cast<std::uint32_t>(
                std::clamp(value * .5 + .5, 0., 1.) * 255. + .5) << (8 * index);
        }
        return result;
    };
    R5CanonicalVertex vertex;
    const std::array<double, 3> position = mix(source.position, 1.f);
    std::ranges::transform(position, vertex.position.begin(),
        [](double value) { return static_cast<float>(value); });
    vertex.uv0 = source.uv0;
    vertex.lod_uv1 = source.uv0;
    vertex.normal_hemi = 0xff000000U | direction(source.normal, {0, 1, 0});
    vertex.tangent_lod_factor = direction(source.tangent, {0, 0, 0});
    vertex.binormal_lod_opacity = 0xff000000U | direction(source.binormal, {0, 0, 0});
    return vertex;
}

// All passes that draw animated models: the G-buffer, the sun, a lamp, the hands,
// and glass. Each picture must be the one of vertices that the CPU has moved.
void AnimatedModelsMatchR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.normal = TowardCamera;
    scene.hemi = 1.f;
    device.set_environment(scene);
    device.frame.hud_view_projection = IdentityMatrix;
    device.frame.inverse_hud_view_projection = device.frame.inverse_view_projection;
    const std::array textures = {device.create_solid(scene.albedo),
        device.create_solid({.2f, .7f, .5f}), device.create_solid({.9f, .3f, .4f}, false, .5f),
        // Moves the picture to the side.
        device.create_solid({.9f, .2f, 0.f}),
        // Stripes show the coordinates, and a bump map the tangents.
        device.create_texture({{.9f, .8f, .1f, 1}, {.1f, .8f, .9f, 1}, {.9f, .1f, .8f, 1},
            {.2f, .3f, .1f, 1}}),
        device.create_texture({{.7f, .95f, .85f, .15f}}), device.create_solid({.5f, .5f, .5f})};
    const auto material = [&](std::size_t texture, const R4MaterialTextures& surface = {}) {
        return device.core.create_sampled_opaque_material(
            textures[texture], {}, R4MaterialRecipe::Opaque, surface);
    };
    const SampledOpaqueMaterialHandle wall = material(0), cloth = material(1),
        glass = material(2), bumps = material(3);
    R4MaterialTextures relief;
    relief.handles[static_cast<std::size_t>(R4SurfaceTexture::Bump)] = textures[5];
    relief.handles[static_cast<std::size_t>(R4SurfaceTexture::BumpError)] = textures[6];
    const SampledOpaqueMaterialHandle skin = material(4, relief);
    const auto ready = [&] {
        return std::ranges::all_of(textures, [&](TextureHandle texture) {
            return device.core.sampled_image_ready(texture); });
    };
    device.add_draw(wall, scene.depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
    // The sky of the environment comes with them.
    for (int frame = 0; frame != 500 && (frame < 20 || !ready()); ++frame)
        device.render_colors();
    Require(ready(), "the textures did not arrive");

    constexpr int Types = 4;
    constexpr int Stripes = 9;
    std::array<std::vector<R5GpuSkinnedVertex>, Types> surfaces;
    std::array<MeshHandle, Types> meshes;
    std::vector<std::uint32_t> indices(150);
    std::iota(indices.begin(), indices.end(), 0U);
    // The game sees most models for the first time while it records a frame.
    RequireStatus(device.core.begin_frame(device.window), Status::Success, "frame did not begin");
    for (int type = 0; type != Types; ++type)
    {
        surfaces[type] = SkinnedSurface(type + 1, 17U + type);
        meshes[type] = device.core.create_skinned_mesh(surfaces[type], indices);
        Require(valid_handle_value(meshes[type]), "a skinned mesh was not created");
    }
    Require(device.core.geometry_arena_statistics().staging_allocated_bytes <= 1024 * 1024,
        "a few small models needed a large upload buffer");
    RequireStatus(device.core.end_frame(), Status::Success, "frame did not end");

    struct Use
    {
        const char* name;
        std::uint32_t material;
        R5GameplayShaderFamily family;
        std::uint32_t flags;
        bool shadow = false;
    };
    const std::uint32_t transparent = r5_ordered_shader_flags("models\\transparent");
    const std::uint32_t distortion =
        r5_distortion_flags(*r5_distortion("models\\xanomaly"), R5TransparentKind::Faded);
    const std::array uses = {
        Use{"world", skin.slot, R5GameplayShaderFamily::SkinnedOpaque, R5GameplayDrawObjectLight},
        Use{"hands", skin.slot, R5GameplayShaderFamily::Hud, 1U},
        Use{"glass", glass.slot, R5GameplayShaderFamily::SkinnedOpaque, transparent},
        Use{"glass in the hands", glass.slot, R5GameplayShaderFamily::Hud, transparent | 1U},
        Use{"distortion", bumps.slot, R5GameplayShaderFamily::SkinnedOpaque, distortion},
        Use{"sun and lamp", skin.slot, R5GameplayShaderFamily::SkinnedOpaque,
            R5GameplayDrawShadowOnly, true},
    };
    // The bones of another model come first.
    constexpr std::uint32_t FirstBone = 7;
    std::list<std::vector<R5CanonicalVertex>> moved;
    const auto draws = [&](const Use& use, int type, float time, bool on_gpu) {
        const std::vector<R5GpuSkinMatrix> pose = SkinnedPose(time);
        device.skins.assign(FirstBone, {});
        device.skins.insert(device.skins.end(), pose.begin(), pose.end());
        device.draws.clear();
        device.triangles.clear();
        device.add_draw(wall, scene.depth, PackedTowardCamera, R5GameplayShaderFamily::RigidOpaque);
        // Their edges show the distortion.
        for (int stripe = 0; stripe != Stripes; ++stripe)
        {
            const float left = -.9f + .2f * static_cast<float>(stripe);
            device.add_draw(cloth, scene.depth, PackedTowardCamera,
                R5GameplayShaderFamily::RigidOpaque, 0,
                {{{left, -1}, {left + .1f, -1}, {left, 9}}});
        }
        R5GameplayDrawInput draw;
        draw.material_index = use.material;
        draw.world = IdentityMatrix;
        if (use.shadow)
        {
            // Between the wall and the sun, or the lamp.
            draw.world[12] = Pixel{}.position(scene.depth)[0];
            draw.world[13] = Pixel{}.position(scene.depth)[1] + .6f;
            draw.world[14] = Pixel{}.position(scene.depth)[2] - 1.3f;
        }
        draw.previous_world = draw.world;
        draw.family = use.family;
        draw.flags = use.flags;
        draw.vegetation_color_scale = {.3f, .4f, .5f, .6f};
        draw.vegetation_color_bias = {.5f, .4f, .3f, .6f};
        draw.index_count = static_cast<std::uint32_t>(indices.size());
        if (on_gpu)
        {
            draw.geometry_index = meshes[type].slot;
            draw.skin_palette_offset = FirstBone;
        }
        else
        {
            std::vector<R5CanonicalVertex>& vertices = moved.emplace_back();
            for (const R5GpuSkinnedVertex& vertex : surfaces[type])
                vertices.push_back(SkinAsInR4(vertex, pose));
            draw.dynamic_canonical_vertices = vertices;
            draw.dynamic_indices = indices;
        }
        // Its two draws share the vertices, as the glass and its distortion do.
        device.draws.push_back(draw);
        device.draws.push_back(draw);
    };
    // A pixel can fall on the other side of an edge.
    const auto different = [](const Image& left, const Image& right) {
        std::size_t count = 0;
        for (std::size_t index = 0; index != left.pixels.size(); ++index)
        {
            float worst = 0.f;
            for (std::size_t channel = 0; channel != 3; ++channel)
                worst = std::max(worst, std::abs(left.pixels[index][channel] -
                    right.pixels[index][channel]) * 255.f);
            count += worst > 2.6f ? 1 : 0;
        }
        return count;
    };
    for (const Use& use : uses)
    {
        device.sun_shadow = use.shadow ? SunShadow(scene) : R5GpuSunShadowData{};
        device.lights.clear();
        device.local_shadows.clear();
        device.shadow_maps = 0;
        device.frame.renderer_settings0[0] = 0;
        if (use.shadow)
        {
            const r4::Color ground = Pixel{}.position(scene.depth);
            FrameLight lamp;
            lamp.position[0] = ground[0];
            lamp.position[1] = ground[1] + .4f;
            lamp.position[2] = ground[2] - 3.f;
            lamp.direction[0] = 0.f;
            lamp.direction[1] = 0.f;
            lamp.direction[2] = 1.f;
            lamp.color[0] = lamp.color[1] = lamp.color[2] = .6f;
            lamp.range = 8.f;
            lamp.cone = 1.2f;
            AddSpot(device, lamp, 0, R5GameplayInvalidIndex);
        }
        for (int type = 0; type != Types; ++type)
        {
            for (const float time : {1.f, -.7f})
            {
                const std::string name = std::string(use.name) + ", " +
                    std::to_string(type + 1) + " bones";
                draws(use, type, time, false);
                device.draws.resize(1 + Stripes);
                const Image empty = device.render_colors();
                draws(use, type, time, false);
                const Image expected = device.render_colors();
                Require(different(expected, empty) > 100, name + " cannot be seen");
                draws(use, type, time, true);
                const std::size_t wrong = different(expected, device.render_colors());
                Log.write(name + ": " + std::to_string(wrong) + " of " +
                    std::to_string(different(expected, empty)) + " pixels differ");
                Require(wrong <= 3, name + " differs from R4 in " + std::to_string(wrong) +
                    " pixels");
            }
        }
    }

    // Draws without a place for their bones must not reach the GPU.
    const MeshHandle rigid = device.create_mesh();
    draws(uses[0], 3, 1.f, true);
    device.draws.resize(2 + Stripes);
    const Image visible = device.render_colors();
    const auto rejected = [&](std::uint32_t palette, std::uint32_t mesh) {
        draws(uses[0], 3, 1.f, true);
        device.draws.resize(2 + Stripes);
        device.draws.back().skin_palette_offset = palette;
        device.draws.back().geometry_index = mesh;
        return different(device.render_colors(), visible) > 100;
    };
    Require(!rejected(FirstBone, meshes[3].slot) && rejected(FirstBone + 1, meshes[3].slot) &&
            rejected(0x80000000U, meshes[3].slot) &&
            rejected(R5GameplayInvalidIndex, meshes[3].slot) &&
            rejected(FirstBone, rigid.slot),
        "a draw with unusable bones was not omitted");
    const std::array<std::uint32_t, 3> outside = {0, 1, 150};
    Require(!valid_handle_value(device.core.create_skinned_mesh(surfaces[0], outside)) &&
            !valid_handle_value(device.core.create_skinned_mesh({}, indices)),
        "an unusable skinned mesh was accepted");

    // The arena keeps a chunk of memory until its last mesh is gone, and the index buffer
    // also while a frame brings geometry.
    device.draws.clear();
    Require(device.core.destroy_mesh(rigid), "a mesh was not destroyed");
    for (const MeshHandle mesh : meshes)
        Require(device.core.destroy_mesh(mesh), "a skinned mesh was not destroyed");
    for (int frame = 0; frame != 4; ++frame)
        device.render_colors();
    Require(device.core.geometry_arena_statistics().device.allocated_bytes == 0,
        "skinned meshes kept geometry memory");
}

// SMAA as its paper describes it, for r5/post/smaa.hlsl: whole pixels instead of
// bilinear reads between them, and counted lines instead of a search table.
namespace smaa
{
constexpr int Width = Image::Width, Height = Image::Height;

struct Preset
{
    float threshold;
    int steps;
    int diagonal;
};
constexpr std::array<Preset, 5> Presets = {
    {{}, {.15f, 4, 0}, {.1f, 8, 0}, {.1f, 16, 8}, {.05f, 32, 16}}};

// Stands in for area_tex_dx11.dds. The values grow evenly within each pattern,
// so that a wrong length or pattern gives a wrong pixel.
std::array<float, 2> area(int x, int y)
{
    if (x >= 80)
        return {static_cast<float>(x - 80 + y + 20), static_cast<float>((x - 80) / 2 + y + 40)};
    const int i = x % 16, j = y % 16, first = x / 16, second = y / 16;
    return {static_cast<float>(2 * i + 3 * j + 5 * first + 11 * second + 10),
        static_cast<float>(3 * i + 2 * j + 7 * first + 6 * second + 5)};
}

// Red and green: an edge at the left and at the top of the pixel.
Image find_edges(const Image& color, const Preset& preset)
{
    const auto delta = [&color](int x0, int y0, int x1, int y1) {
        float result = 0.f;
        for (std::size_t channel = 0; channel != 3; ++channel)
            result = std::max(result,
                std::abs(color.at(x0, y0)[channel] - color.at(x1, y1)[channel]));
        return result;
    };
    Image edges;
    for (int y = 0; y != Height; ++y)
    {
        for (int x = 0; x != Width; ++x)
        {
            const float left = delta(x, y, x - 1, y), top = delta(x, y, x, y - 1);
            const float strongest = std::max({left, top, delta(x, y, x + 1, y),
                delta(x, y, x, y + 1), delta(x - 1, y, x - 2, y), delta(x, y - 1, x, y - 2)});
            edges.at(x, y) = {
                left >= preset.threshold && strongest <= 2.f * left ? 1.f : 0.f,
                top >= preset.threshold && strongest <= 2.f * top ? 1.f : 0.f};
        }
    }
    return edges;
}

// Weights of a straight line. along(u, v) is an edge of the line, across(u, v) one
// that crosses it, and u runs along the line.
template <class Edge>
std::array<float, 2> line_weights(
    int u, int v, const Preset& preset, const Edge& along, const Edge& across)
{
    const auto crossed = [&](int at) { return across(at, v) + across(at, v - 1) > 0.f; };
    int before = 0, after = 0;
    while (before != 2 * preset.steps - 1 && !crossed(u - before) && along(u - before - 1, v) > 0.f)
        ++before;
    while (after != 2 * preset.steps && !crossed(u + after + 1) && along(u + after + 1, v) > 0.f)
        ++after;
    const int start = u - before, stop = u + after + 1;
    // 3 below, 1 above, 4 for both.
    const auto pattern = [&](int at) {
        return static_cast<int>(3.f * across(at, v) + across(at, v - 1)) * 16;
    };
    // The table holds square roots, and is read between two of its entries.
    const float x = std::sqrt(static_cast<float>(before)), y = std::sqrt(static_cast<float>(after));
    const auto origin = area(pattern(start), pattern(stop));
    const auto right = area(pattern(start) + 1, pattern(stop));
    const auto down = area(pattern(start), pattern(stop) + 1);
    std::array<float, 2> weights;
    for (std::size_t side = 0; side != 2; ++side)
        weights[side] = origin[side] + (right[side] - origin[side]) * x +
            (down[side] - origin[side]) * y;
    if (preset.diagonal != 0)
    {
        // Keeps three quarters of a corner, at the nearer end of the line.
        const float share = before == after ? .375f : .75f;
        const float first = before <= after ? share : 0.f, second = after <= before ? share : 0.f;
        weights[0] *= std::max(
            1.f - first * across(start, v + 1) - second * across(stop, v + 1), 0.f);
        weights[1] *= std::max(
            1.f - first * across(start, v - 2) - second * across(stop, v - 2), 0.f);
    }
    return weights;
}

std::array<float, 2> diagonal_weights(const Image& edges, int x, int y, int limit)
{
    const auto left = [&edges](int px, int py) { return edges.at(px, py)[0]; };
    const auto top = [&edges](int px, int py) { return edges.at(px, py)[1]; };
    struct End
    {
        int distance = 0;
        bool open = false;
        bool top = false;
    };
    // shift: where the left edge of a step lies.
    const auto search = [&](int dx, int dy, int shift) {
        End end{-1, true, false};
        while (end.distance < limit - 1 && end.open)
        {
            ++end.distance;
            const int px = x + dx * (end.distance + 1), py = y + dy * (end.distance + 1);
            end.top = top(px, py) > 0.f;
            end.open = end.top && left(px + shift, py) > 0.f;
        }
        return end;
    };
    const auto lookup = [](const End& first, const End& second, float a, float b, float c,
                            float d) {
        const int start = first.open ? 0 : static_cast<int>(2.f * a + b);
        const int stop = second.open ? 0 : static_cast<int>(2.f * c + d);
        return area(80 + 20 * start + first.distance, 20 * stop + second.distance);
    };
    std::array<float, 2> weights = {};
    End first, second = search(1, -1, 0);
    if (left(x, y) > 0.f)
    {
        first = search(-1, 1, 0);
        first.distance += first.top;
    }
    if (first.distance + second.distance > 2)
    {
        const int d = first.distance, e = second.distance;
        weights = lookup(first, second, top(x - d - 1, y + d), left(x - d, y + d),
            top(x + e + 1, y - e), left(x + e + 1, y - e - 1));
    }
    first = search(-1, -1, 1);
    second = {};
    if (left(x + 1, y) > 0.f)
    {
        second = search(1, 1, 1);
        second.distance += second.top;
    }
    if (first.distance + second.distance > 2)
    {
        const int d = first.distance, e = second.distance;
        const auto more = lookup(first, second, top(x - d - 1, y - d), left(x - d, y - d - 1),
            top(x + e + 1, y + e), left(x + e + 1, y + e));
        weights = {weights[0] + more[1], weights[1] + more[0]};
    }
    return weights;
}

Image find_weights(const Image& edges, const Preset& preset)
{
    Image result;
    using Edge = std::function<float(int, int)>;
    const Edge left = [&](int x, int y) { return edges.at(x, y)[0]; };
    const Edge top = [&](int x, int y) { return edges.at(x, y)[1]; };
    const Edge left_by_row = [&](int y, int x) { return edges.at(x, y)[0]; };
    const Edge top_by_row = [&](int y, int x) { return edges.at(x, y)[1]; };
    for (int y = 0; y != Height; ++y)
    {
        for (int x = 0; x != Width; ++x)
        {
            std::array<float, 2> horizontal = {}, vertical = {};
            bool diagonal = false;
            if (top(x, y) > 0.f)
            {
                if (preset.diagonal != 0)
                    horizontal = diagonal_weights(edges, x, y, preset.diagonal);
                diagonal = horizontal[0] + horizontal[1] > 0.f;
                if (!diagonal)
                    horizontal = line_weights(x, y, preset, top, left);
            }
            if (left(x, y) > 0.f && !diagonal)
                vertical = line_weights(y, x, preset, left_by_row, top_by_row);
            const std::array<float, 4> weights = {
                horizontal[0], horizontal[1], vertical[0], vertical[1]};
            for (std::size_t side = 0; side != 4; ++side)
                result.at(x, y)[side] = std::min(std::round(weights[side]), 255.f) / 255.f;
        }
    }
    return result;
}

Image blend(const Image& color, const Image& weights)
{
    Image result = color;
    for (int y = 0; y != Height; ++y)
    {
        for (int x = 0; x != Width; ++x)
        {
            const float right = weights.at(x + 1, y)[3], bottom = weights.at(x, y + 1)[1];
            const float left = weights.at(x, y)[2], top = weights.at(x, y)[0];
            if (right + bottom + left + top == 0.f)
                continue;
            const bool horizontal = std::max(right, left) > std::max(bottom, top);
            const float forward = horizontal ? right : bottom, back = horizontal ? left : top;
            const int dx = horizontal, dy = !horizontal;
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                const float own = color.at(x, y)[channel];
                result.at(x, y)[channel] =
                    (forward * std::lerp(own, color.at(x + dx, y + dy)[channel], forward) +
                        back * std::lerp(own, color.at(x - dx, y - dy)[channel], back)) /
                    (forward + back);
            }
        }
    }
    return result;
}

// SearchTex.py of SMAA. The result equals the search_tex.dds of the game.
std::vector<std::byte> search_table()
{
    constexpr auto bit = [](int value, int index) { return (value >> index) & 1; };
    // The 16 patterns of four edges, by their bilinear value in units of 1/32.
    std::array<int, 33> patterns;
    patterns.fill(-1);
    for (int value = 0; value != 16; ++value)
        patterns[bit(value, 0) + 3 * bit(value, 1) + 7 * bit(value, 2) + 21 * bit(value, 3)] =
            value;
    std::vector<std::byte> pixels(64 * 16 * 4);
    for (int y = 0; y != 16; ++y)
    {
        for (int x = 0; x != 64; ++x)
        {
            const int left = patterns[x % 33], top = patterns[32 - y];
            int length = 0;
            if (left >= 0 && top >= 0 && bit(top, 3))
            {
                const bool passes = !bit(left, 1) && !bit(left, 3);
                if (x < 33)
                    length = 1 + (bit(top, 2) && passes);
                else if (passes)
                    length = 1 + (bit(top, 2) && !bit(left, 0) && !bit(left, 2));
            }
            for (int channel = 0; channel != 4; ++channel)
                pixels[(y * 64 + x) * 4 + channel] = static_cast<std::byte>(127 * length);
        }
    }
    return pixels;
}
} // namespace smaa

void AntialiasingMatchesSmaa()
{
    ColorDevice device;
    const auto upload = [&device](std::uint32_t width, std::uint32_t height,
                            std::vector<std::byte> data) {
        const TextureHandle texture = device.core.reserve_sampled_image({
            .format = TextureFormat::Rgba8Unorm, .width = width, .height = height,
            .mip_levels = 1, .array_layers = 1});
        R5PreparedSampledImage image;
        image.width = width;
        image.height = height;
        image.mip_levels = image.array_layers = 1;
        image.subresources.push_back(
            {.width = width, .height = height, .data_size = data.size()});
        image.data = std::move(data);
        Require(device.core.enqueue_sampled_image(texture, std::move(image)),
            "texture upload was not queued");
        return texture;
    };
    std::vector<std::byte> area(160 * 560 * 4);
    for (int y = 0; y != 80; ++y)
    {
        for (int x = 0; x != 160; ++x)
        {
            const auto value = smaa::area(x, y);
            for (std::size_t side = 0; side != 2; ++side)
                area[(y * 160 + x) * 4 + side] = static_cast<std::byte>(value[side]);
        }
    }

    // Even light, so that every shape has one color.
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    device.set_environment(scene);
    device.images.smaa_area = upload(160, 560, std::move(area));
    device.images.smaa_search = upload(64, 16, smaa::search_table());
    std::vector<TextureHandle> textures = {device.images.smaa_area, device.images.smaa_search};
    using Corners = std::array<std::array<float, 2>, 3>;
    const auto shape = [&](const r4::Color& color, float depth, const Corners& corners) {
        textures.push_back(device.create_solid(color));
        device.add_draw(device.create_material(textures.back()), depth,
            ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque, 0, corners);
    };
    shape({.2f, .2f, .3f}, .9f, {{{-1, -1}, {3, -1}, {-1, 3}}});
    // Nearly level and nearly upright lines, longer than the shortest search.
    shape({.9f, .5f, .2f}, .8f, {{{-.95f, -.9f}, {-.1f, -.83f}, {-.9f, -.2f}}});
    shape({.3f, .8f, .4f}, .7f, {{{.05f, -.9f}, {.09f, .3f}, {.45f, -.88f}}});
    // Diagonals in both directions, in square pixels.
    shape({.9f, .9f, .8f}, .6f, {{{.5f, -.9f}, {.95f, -.1f}, {.5f, -.1f}}});
    shape({.1f, .6f, .9f}, .5f, {{{-.9f, .8f}, {-.4f, -.09f}, {-.4f, .8f}}});
    // Corners, and thin shapes that give short lines.
    shape({.8f, .1f, .1f}, .4f, {{{-.2f, .1f}, {.3f, .1f}, {-.2f, .9f}}});
    shape({.95f, .95f, .1f}, .3f, {{{.3f, .3f}, {.95f, .52f}, {.3f, .33f}}});
    shape({.6f, .2f, .7f}, .2f, {{{.5f, .6f}, {.9f, .62f}, {.7f, .95f}}});
    // A rim of about one pixel in a similar shade, on black: its inner edge is
    // weak beside the outer one, and SMAA leaves it out.
    shape({.02f, .02f, .02f}, .196f, {{{.52f, -.075f}, {.98f, .025f}, {.585f, .33f}}});
    shape({.7f, .7f, .7f}, .195f, {{{.55f, -.04f}, {.93f, .03f}, {.6f, .27f}}});
    shape({1.f, 1.f, 1.f}, .194f, {{{.5575f, -.024f}, {.905f, .036f}, {.605f, .24f}}});
    // Slivers in rising shades, for contrast near the thresholds.
    for (int index = 0; index != 24; ++index)
    {
        const float step = static_cast<float>(index);
        const float left = -.96f + .036f * step, shade = .06f + .035f * step;
        shape({shade, shade, shade}, .19f - .005f * step,
            {{{left, .82f}, {left + .05f, .83f}, {left + .012f, .99f}}});
    }

    const auto capture = [&](std::uint32_t quality) {
        device.frame.renderer_settings1[0] = quality;
        return device.render_colors();
    };
    const auto ready = [&] {
        return std::ranges::all_of(textures,
            [&device](TextureHandle texture) { return device.core.sampled_image_ready(texture); });
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
        capture(0);
    Require(ready(), "the textures did not arrive");

    const Image plain = capture(0);
    for (std::uint32_t quality = 1; quality != 5; ++quality)
    {
        const smaa::Preset& preset = smaa::Presets[quality];
        const Image expected = smaa::blend(
            plain, smaa::find_weights(smaa::find_edges(plain, preset), preset));
        const Image actual = capture(quality);
        int smoothed = 0, wrong = 0;
        std::string first;
        for (int y = 0; y != Image::Height; ++y)
        {
            for (int x = 0; x != Image::Width; ++x)
            {
                float change = 0.f, error = 0.f;
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    change = std::max(change,
                        std::abs(expected.at(x, y)[channel] - plain.at(x, y)[channel]));
                    error = std::max(error,
                        std::abs(expected.at(x, y)[channel] - actual.at(x, y)[channel]));
                }
                smoothed += change > 8 / 255.f;
                // A blend weight can round either way, and filtering is exact to
                // 1/256 of a pixel. That is up to three steps on these shapes.
                if (error > 3.1f / 255.f && ++wrong == 1)
                    first = " at " + std::to_string(x) + "," + std::to_string(y) + " by " +
                        std::to_string(error * 255.f);
            }
        }
        const std::string name = "SMAA quality " + std::to_string(quality) + ": " +
            std::to_string(smoothed) + " smoothed pixels, " + std::to_string(wrong) + " wrong";
        Log.write(name);
        Require(smoothed > 200 && wrong == 0, name + first);
    }
    Require(!device.core.fatal_failed(), "antialiasing was fatal");
}

// R4 combine_2_naa.ps, img_corrections.h, and tonemapping.h.
Image r4_combine_2(const Image& scene, const R5PictureSettings& settings, const Image* glow = nullptr)
{
    const auto film = [&settings](float color) {
        const auto& [a, b, c, d, e, f] = settings.film;
        return (color * (a * color + c * b) + d * e) / (color * (a * color + b) + d * f) - e / f;
    };
    constexpr r4::Color luminance = {.2125f, .7154f, .0721f};
    Image result;
    for (int y = 0; y != Image::Height; ++y)
    {
        for (int x = 0; x != Image::Width; ++x)
        {
            const auto& source = scene.at(x, y);
            r4::Color color = {source[0], source[1], source[2]};
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                float& value = color[channel];
                if (glow)
                    value = 1.f - (1.f - value) * (1.f - glow->at(x, y)[channel]);
                if (settings.film_curve)
                    value = std::pow(film(value * settings.film_exposure) /
                        film(settings.film_white), 1.f / settings.film_gamma);
                value *= settings.exposure;
            }
            const float bright = r4::dot(color, luminance);
            if (settings.color_grading != std::array<float, 3>{})
            {
                const float share = r4::saturate(bright * .15f);
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    const float tint = std::lerp(
                        settings.color_grading[channel] * r4::saturate(bright * 2.f), 1.f,
                        r4::saturate(bright - .5f) * 2.f);
                    color[channel] = r4::saturate(std::lerp(color[channel], tint, share));
                }
            }
            const float gray = r4::dot(color, luminance);
            const float across = (static_cast<float>(x) + .5f) / Image::Width - .5f;
            const float down = (static_cast<float>(y) + .5f) / Image::Height - .5f;
            const float reach = std::min(2.f * std::hypot(across, down) /
                (std::numbers::sqrt2_v<float> * (1.f - settings.vignette[2])), 1.f);
            const float shade =
                std::lerp(1.f - settings.vignette[1], 1.f - settings.vignette[0], reach);
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                const float value = std::lerp(gray, color[channel], settings.saturation);
                result.at(x, y)[channel] = std::round(r4::saturate(
                    std::pow(std::max(value, 0.f), 1.f / settings.gamma) * shade) * 255.f) / 255.f;
            }
        }
    }
    return result;
}

// The largest difference of two pictures, in steps of 8 bits.
float difference(const Image& left, const Image& right)
{
    float result = 0.f;
    for (std::size_t index = 0; index != left.pixels.size(); ++index)
    {
        for (std::size_t channel = 0; channel != 3; ++channel)
            result = std::max(result, std::abs(left.pixels[index][channel] -
                right.pixels[index][channel]) * 255.f);
    }
    return result;
}

// R4 phase_pp with postprocess.ps and postprocess_cm.ps, on a finished picture.
struct ScreenEffectTextures
{
    // Rows of square textures.
    std::vector<std::array<float, 4>> noise;
    // Columns.
    std::array<std::vector<std::array<float, 4>>, 2> color_maps;
};

r4::Color between(const std::array<float, 4>& first, const std::array<float, 4>& second, float share)
{
    r4::Color color;
    for (std::size_t channel = 0; channel != 3; ++channel)
        color[channel] = std::lerp(first[channel], second[channel], share);
    return color;
}

Image r4_postprocess(const Image& scene, const R5ScreenEffects& effects,
    const ScreenEffectTextures& textures, int noise_shift)
{
    // c.x + 0.5 cancels the half pixel that phase_pp adds to its coordinates.
    const auto read = [&scene](float x, float y) {
        const float left = std::floor(x), top = std::floor(y);
        const int px = static_cast<int>(left), py = static_cast<int>(top);
        r4::Color color;
        for (std::size_t channel = 0; channel != 3; ++channel)
            color[channel] = std::lerp(
                std::lerp(scene.at(px, py)[channel], scene.at(px + 1, py)[channel], x - left),
                std::lerp(scene.at(px, py + 1)[channel], scene.at(px + 1, py + 1)[channel],
                    x - left), y - top);
        return color;
    };
    const float color_share = std::floor((1.f - effects.gray) * 255.f) / 255.f;
    const float clean_share = std::floor((1.f - effects.noise) * 255.f) / 255.f;
    const int rows = static_cast<int>(textures.noise.size());
    const int tile = static_cast<int>(std::ceil(static_cast<float>(rows) * effects.noise_scale));
    Image result;
    for (int y = 0; y != Image::Height; ++y)
    {
        for (int x = 0; x != Image::Width; ++x)
        {
            const float shift_x = .5f * effects.duality[0], shift_y = .5f * effects.duality[1];
            const float first_x = static_cast<float>(x) * (1.f - shift_x) + .5f * effects.blur;
            const float first_y = static_cast<float>(y) * (1.f - shift_y) + .5f * effects.blur;
            const r4::Color first = read(first_x, first_y),
                second = read(first_x + shift_x * Image::Width, first_y + shift_y * Image::Height);
            r4::Color image;
            for (std::size_t channel = 0; channel != 3; ++channel)
                image[channel] = (first[channel] + second[channel]) * .5f;
            if (effects.color_map_influence > 0.f)
            {
                const float brightness = (image[0] + image[1] + image[2]) * .3333f;
                const auto mapped = [&](std::size_t index) {
                    const auto& map = textures.color_maps[index];
                    const float at = std::clamp(brightness * static_cast<float>(map.size()) - .5f,
                        0.f, static_cast<float>(map.size() - 1));
                    const auto low = static_cast<std::size_t>(at);
                    return between(map[low], map[std::min(low + 1, map.size() - 1)],
                        at - static_cast<float>(low));
                };
                const r4::Color low = mapped(0), high = mapped(1);
                for (std::size_t channel = 0; channel != 3; ++channel)
                    image[channel] = std::lerp(image[channel],
                        std::lerp(low[channel], high[channel], effects.color_map_interpolate),
                        effects.color_map_influence);
            }
            const float gray = r4::dot(image, effects.color_gray);
            // The noise starts in the middle of a pixel of its own.
            const float noise_row = (static_cast<float>(noise_shift) + .5f +
                static_cast<float>(y) / Image::Height *
                    static_cast<float>((Image::Height / tile + 1) * tile)) /
                static_cast<float>(tile) * static_cast<float>(rows) - .5f;
            const int row = static_cast<int>(std::floor(noise_row));
            const r4::Color grain = between(textures.noise[(row % rows + rows) % rows],
                textures.noise[((row + 1) % rows + rows) % rows],
                noise_row - static_cast<float>(row));
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                const float clean = std::lerp(gray, image[channel], color_share);
                const float noised = clean * grain[channel] * 2.f;
                result.at(x, y)[channel] = std::clamp((std::lerp(noised, clean, clean_share) *
                    effects.color_base[channel] + effects.color_add[channel]) * 2.f, 0.f, 1.f);
            }
        }
    }
    return result;
}

void ScreenEffectsMatchR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    device.set_environment(scene);
    ScreenEffectTextures textures;
    textures.noise = {{.2f, .4f, .6f, 1}, {.8f, .6f, .2f, 1}, {.4f, .8f, .4f, 1},
        {.6f, .2f, .8f, 1}};
    textures.color_maps = {{{{0, .2f, .4f, 1}, {.8f, .4f, 0, 1}, {1, 1, .2f, 1}, {1, 1, 1, 1}},
        {{.2f, 0, 0, 1}, {.4f, .8f, .2f, 1}}}};
    device.images.noise = device.create_texture(textures.noise);
    // create_texture makes rows, and a color map is read along its columns.
    for (std::size_t index = 0; index != 2; ++index)
    {
        const auto& map = textures.color_maps[index];
        const auto size = static_cast<std::uint32_t>(map.size());
        R5PreparedSampledImage image;
        image.width = image.height = size;
        image.mip_levels = image.array_layers = 1;
        for (std::uint32_t texel = 0; texel != size * size; ++texel)
        {
            for (const float channel : map[texel % size])
                image.data.push_back(Unorm(channel));
        }
        image.subresources.push_back(
            {.width = size, .height = size, .data_size = image.data.size()});
        device.images.color_maps[index] = device.core.reserve_sampled_image(
            {.format = TextureFormat::Rgba8Unorm, .width = size, .height = size,
                .mip_levels = 1, .array_layers = 1});
        Require(device.core.enqueue_sampled_image(
                    device.images.color_maps[index], std::move(image)),
            "texture upload was not queued");
    }
    std::vector<TextureHandle> pending = {device.images.noise, device.images.color_maps[0],
        device.images.color_maps[1]};
    const auto shape = [&](const r4::Color& color, float depth,
                           const std::array<std::array<float, 2>, 3>& corners) {
        pending.push_back(device.create_solid(color));
        device.add_draw(device.create_material(pending.back()), depth,
            ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque, 0, corners);
    };
    shape({.4f, .5f, .7f}, .9f, {{{-1, -1}, {3, -1}, {-1, 3}}});
    shape({.9f, .3f, .1f}, .8f, {{{-.8f, -.7f}, {.6f, -.4f}, {-.3f, .8f}}});
    shape({.1f, .7f, .2f}, .7f, {{{.1f, -.9f}, {.9f, .3f}, {.3f, .9f}}});
    const auto ready = [&] {
        return std::ranges::all_of(pending,
            [&device](TextureHandle texture) { return device.core.sampled_image_ready(texture); });
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
        device.render_colors();
    Require(ready(), "the textures did not arrive");
    const Image plain = device.render_colors();

    const auto check = [&](const std::string& name, const R5ScreenEffects& effects,
                           float smallest_change) {
        constexpr std::uint32_t shift = 3;
        const auto tile = r4_noise_tile(effects, 4, 4);
        store_r4_screen_effects(
            effects, {Image::Width, Image::Height}, tile, {shift, shift}, device.frame);
        const Image actual = device.render_colors();
        const Image expected = r4_postprocess(plain, effects, textures, shift);
        const float change = difference(expected, plain), error = difference(expected, actual);
        const std::string text = name + ": changes up to " + std::to_string(change) +
            ", largest error " + std::to_string(error);
        Log.write(text);
        Require(change >= smallest_change && error <= 2.1f, text);
    };
    // Even here R4 darkens the picture, by up to one step of 255.
    check("no effect", {}, .3f);
    check("tint", {.color_base = {.7f, .4f, .3f}, .color_add = {.1f, 0.f, -.05f}}, 20.f);
    check("gray", {.gray = .7f, .color_gray = {.5f, .3f, .2f}}, 20.f);
    check("noise", {.noise = .8f, .noise_scale = 5.f}, 20.f);
    check("double vision", {.duality = {.06f, .03f}}, 20.f);
    check("blur", {.blur = 1.f}, 20.f);
    check("color map", {.color_map_influence = .6f, .color_map_interpolate = .3f}, 20.f);
    check("all effects", {.blur = .6f, .gray = .3f, .duality = {.02f, .05f}, .noise = .4f,
        .noise_scale = 3.f, .color_base = {.5f, .6f, .4f}, .color_add = {0.f, .05f, .02f},
        .color_map_influence = .5f, .color_map_interpolate = .8f}, 20.f);
    Require(!device.core.fatal_failed(), "screen effects were fatal");
}

// R4 gasmask_dudv.ps and gasmask_drops.ps, as two passes like there. The values
// that gasmask_drops.ps computes but does not show are left out.
namespace r4_visor
{
using Float2 = std::array<float, 2>;

float fraction(float value) { return value - std::floor(value); }

float smoothstep(float from, float to, float value)
{
    const float share = r4::saturate((value - from) / (to - from));
    return share * share * (3.f - 2.f * share);
}

float mod289(float value) { return value - std::floor(value * (1.f / 289.f)) * 289.f; }
float permute(float value) { return mod289((value * 34.f + 1.f) * value); }

float snoise_2D(float vx, float vy)
{
    constexpr float Cx = .211324865405187f, Cy = .366025403784439f;
    const float skew = (vx + vy) * Cy;
    float ix = std::floor(vx + skew), iy = std::floor(vy + skew);
    const float unskew = (ix + iy) * Cx;
    const float x0 = vx - ix + unskew, y0 = vy - iy + unskew;
    const float i1x = x0 > y0 ? 1.f : 0.f, i1y = 1.f - i1x;
    const std::array<Float2, 3> corners = {{{x0, y0}, {x0 + Cx - i1x, y0 + Cx - i1y},
        {x0 - .577350269189626f, y0 - .577350269189626f}}};
    ix = mod289(ix);
    iy = mod289(iy);
    const std::array<Float2, 3> steps = {{{0.f, 0.f}, {i1x, i1y}, {1.f, 1.f}}};
    float result = 0.f;
    for (std::size_t corner = 0; corner != 3; ++corner)
    {
        const auto [x, y] = corners[corner];
        const float p = permute(permute(iy + steps[corner][1]) + ix + steps[corner][0]);
        const float m = std::max(.5f - (x * x + y * y), 0.f);
        const float gradient = 2.f * fraction(p * .024390243902439f) - 1.f;
        const float h = std::abs(gradient) - .5f;
        const float a = gradient - std::floor(gradient + .5f);
        result += m * m * m * m *
            (1.79284291400159f - .85373472095314f * (a * a + h * h)) * (a * x + h * y);
    }
    return 130.f * result;
}

std::array<float, 3> N13(float p)
{
    std::array<float, 3> p3 = {fraction(p * .1031f), fraction(p * .11369f), fraction(p * .13787f)};
    const float sum = p3[0] * (p3[1] + 19.19f) + p3[1] * (p3[2] + 19.19f) + p3[2] * (p3[0] + 19.19f);
    for (float& value : p3)
        value += sum;
    return {fraction((p3[0] + p3[1]) * p3[2]), fraction((p3[0] + p3[2]) * p3[1]),
        fraction((p3[1] + p3[2]) * p3[0])};
}

float Saw(float b, float t) { return smoothstep(0.f, b, t) * smoothstep(1.f, b, t); }

float DropLayer2(Float2 uv, float t)
{
    const float upward = 1.f - uv[1];
    const float column = std::floor(uv[0] * 18.f);
    uv[1] = upward + t * .75f + fraction(std::sin(column * 12345.564f) * 7658.76f);
    const float row = std::floor(uv[1] * 4.f);
    const auto n = N13(column * 35.2f + row * 2376.1f);
    const float cell_x = fraction(uv[0] * 18.f) - .5f, cell_y = fraction(uv[1] * 4.f);
    float x = n[0] - .5f;
    x += std::sin(upward + std::sin(upward)) * (.5f - std::abs(x)) * (n[2] - .5f);
    x *= .7f;
    const float y = (Saw(.85f, fraction(t + n[2])) - .5f) * .9f + .5f;
    const float main_drop =
        smoothstep(.5f, 0.f, std::hypot((cell_x - x) * 2.f, (cell_y - y) * 9.f));
    const float r = std::sqrt(smoothstep(1.f, y, cell_y));
    const float trail_front = smoothstep(-.02f, .02f, cell_y - y);
    const float droplets = smoothstep(.3f, 0.f,
        std::hypot(cell_x - x, cell_y - (fraction(upward) + (cell_y - .5f))));
    return main_drop + droplets * r * trail_front;
}

float StaticDrops(Float2 uv, float t)
{
    const float column = std::floor(uv[0] * 40.f), row = std::floor(uv[1] * 40.f);
    const auto n = N13(column * 107.45f + row * 3543.654f);
    const float d = std::hypot(fraction(uv[0] * 40.f) - .5f - (n[0] - .5f) * .7f,
        fraction(uv[1] * 40.f) - .5f - (n[1] - .5f) * .7f);
    return smoothstep(.5f, 0.f, d) * fraction(n[2] * 10.f) * Saw(.025f, fraction(t + n[2]));
}

float Drops(Float2 uv, float t, float amount)
{
    // l_jh2 with its turbulence settings.
    const float noise = snoise_2D(uv[0] * 15.f, uv[1] * 15.f) * .5f, l = std::sin(.1f / 3.f);
    const Float2 r = {(noise + noise / 4.f - 1.5f) * l, (noise + noise / 2.f - 1.5f) * l};
    const Float2 bent = {r4::saturate(uv[0] + .35f * r[0]), r4::saturate(uv[1] + 2.f * r[1])};
    const Float2 mixed = {std::lerp(uv[0], bent[0], .33f), std::lerp(uv[1], bent[1], .33f)};
    return smoothstep(.3f, 1.f, StaticDrops(mixed, t) * smoothstep(-.5f, 4.f, amount) * 8.f +
        DropLayer2(mixed, t) * smoothstep(.25f, .75f, amount) +
        DropLayer2({mixed[0] * 1.75f, mixed[1] * 1.75f}, t) * smoothstep(0.f, .5f, amount));
}

// smp_nofilter: the pixel that contains the coordinates.
r4::Color nearest(const Image& image, float u, float v)
{
    const auto& pixel = image.at(static_cast<int>(std::floor(u * Image::Width)),
        static_cast<int>(std::floor(v * Image::Height)));
    return {pixel[0], pixel[1], pixel[2]};
}

r4::Color linear(const Image& image, float u, float v)
{
    const float x = std::clamp(u * Image::Width - .5f, 0.f, Image::Width - 1.f);
    const float y = std::clamp(v * Image::Height - .5f, 0.f, Image::Height - 1.f);
    const int left = static_cast<int>(x), top = static_cast<int>(y);
    r4::Color color;
    for (std::size_t channel = 0; channel != 3; ++channel)
        color[channel] = std::lerp(std::lerp(image.at(left, top)[channel],
            image.at(left + 1, top)[channel], x - left), std::lerp(image.at(left, top + 1)[channel],
            image.at(left + 1, top + 1)[channel], x - left), y - top);
    return color;
}

template<class Shade>
Image pass(Shade shade)
{
    Image result;
    for (int y = 0; y != Image::Height; ++y)
    {
        for (int x = 0; x != Image::Width; ++x)
        {
            const r4::Color color = shade((static_cast<float>(x) + .5f) / Image::Width,
                (static_cast<float>(y) + .5f) / Image::Height);
            for (std::size_t channel = 0; channel != 3; ++channel)
                result.at(x, y)[channel] =
                    std::round(r4::saturate(color[channel]) * 255.f) / 255.f;
        }
    }
    return result;
}

Image dudv(const Image& scene, const std::vector<std::array<float, 4>>& cracks, bool reflects)
{
    constexpr float Aspect = static_cast<float>(Image::Width) / Image::Height;
    return pass([&](float u, float v) {
        const auto& crack = cracks[static_cast<std::size_t>(v * static_cast<float>(cracks.size()))];
        // The texture has 8 bits.
        const auto texel = [&crack](std::size_t channel) {
            return std::round(crack[channel] * 255.f) / 255.f;
        };
        const float tx = u + (texel(0) * 2.f - 1.f) * .05f, ty = v + (texel(1) * 2.f - 1.f) * .05f;
        r4::Color image = nearest(scene, tx, ty);
        for (float& channel : image)
            channel += texel(3) * channel * .25f;
        const float share = smoothstep(.8f, 1.f, std::hypot((u - .5f) * Aspect, v - .5f));
        const float x = std::hypot(tx - .5f, (ty - .5f) / Aspect);
        if (!reflects || x < .45f)
            return image;
        const float p = r4::saturate((x / .45f - 1.f) * 2.f);
        r4::Color sum = {};
        for (int index = 0; index != 16; ++index)
        {
            const float N = 1.f - p / .6f + .4f * (static_cast<float>(index) / 15.f) * p;
            const r4::Color color =
                linear(scene, (.5f - tx) * -N + .5f, (.5f - ty) * -N + .5f);
            for (std::size_t channel = 0; channel != 3; ++channel)
                sum[channel] += color[channel] / 16.f;
        }
        for (std::size_t channel = 0; channel != 3; ++channel)
            image[channel] = std::lerp(
                image[channel], (image[channel] + .5f * sum[channel]) / 1.5f, share);
        return image;
    });
}

Image drops(const Image& scene, float amount, float speed, float time)
{
    const float t = speed * (time + amount * 2.f) * .2f;
    return pass([&](float u, float v) {
        const float here = Drops({u, v}, t, amount);
        return nearest(scene, u + Drops({u + .00005f, v}, t, amount) - here,
            v + Drops({u, v + .00005f}, t, amount) - here);
    });
}
} // namespace r4_visor

// The glass of the gas mask: cracks, reflection, and rain drops.
void VisorMatchesR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    device.set_environment(scene);
    // Undamaged glass moves the image very little.
    std::vector<std::array<float, 4>> cracks = {{.5f, .49f, .5f, 0}, {.9f, .2f, .5f, 1},
        {.5f, .5f, .5f, 0}, {.1f, .7f, .5f, .4f}, {0, 0, .5f, .2f}, {1, 1, .5f, .8f},
        {.45f, .6f, .5f, 0}};
    device.images.visor_cracks = device.create_texture(cracks);
    std::vector<TextureHandle> pending = {device.images.visor_cracks};
    std::vector<SampledOpaqueMaterialHandle> materials;
    for (const r4::Color& color : {r4::Color{.4f, .5f, .7f}, {0, .9f, .6f}, {.5f, .4f, .1f},
             {.9f, .1f, .5f}})
    {
        pending.push_back(device.create_solid(color));
        materials.push_back(device.create_material(pending.back()));
    }
    const auto shape = [&](std::size_t material, float depth,
                           const std::array<std::array<float, 2>, 3>& corners) {
        device.add_draw(materials[material], depth, ColorDevice::normal_hemi(1.f),
            R5GameplayShaderFamily::RigidOpaque, 0, corners);
    };
    shape(0, .9f, {{{-1, -1}, {3, -1}, {-1, 3}}});
    // Rain drops move the image only a little, so they need many edges to show.
    for (int index = 0; index != 80; ++index)
    {
        const float x = -1.1f + static_cast<float>(index) / 36.f;
        shape(1 + index % 3, .8f - static_cast<float>(index) * .005f,
            {{{x, -1.1f}, {x + .025f, -1.1f}, {x + (index % 2 ? .3f : -.3f), 1.1f}}});
    }
    const TextureHandle distortion = device.create_solid({1.f, 127.f / 255.f, 0.f}, false, .6f);
    pending.push_back(distortion);
    const auto ready = [&] {
        return std::ranges::all_of(pending,
            [&device](TextureHandle texture) { return device.core.sampled_image_ready(texture); });
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
        device.render_colors();
    Require(ready(), "the textures did not arrive");
    const Image plain = device.render_colors();

    constexpr float Time = 7.3f;
    device.frame.time_and_frame[0] = Time;
    // The movement of a drop can round to the next pixel. "allowed" is the share of
    // such pixels among those that the effect changes.
    const auto compare = [&](const std::string& name, const Image& before, const Image& expected,
                             float smallest_change, float allowed) {
        const Image actual = device.render_colors();
        int changed = 0, wrong = 0;
        for (std::size_t index = 0; index != plain.pixels.size(); ++index)
        {
            const auto differs = [&](const Image& left, const Image& right, float steps) {
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    if (std::abs(left.pixels[index][channel] - right.pixels[index][channel]) *
                            255.f > steps)
                        return true;
                }
                return false;
            };
            changed += differs(expected, before, 8.f);
            wrong += differs(expected, actual, 2.1f);
        }
        const float share = static_cast<float>(changed) / static_cast<float>(plain.pixels.size());
        const std::string text = name + ": changes " + std::to_string(changed) + " pixels, " +
            std::to_string(wrong) + " are wrong";
        Log.write(text);
        Require(share >= smallest_change &&
            static_cast<float>(wrong) <= allowed * static_cast<float>(changed), text);
    };
    device.frame.visor = {0, 1, 1, 1};
    compare("no mask", plain, plain, 0.f, 0.f);
    device.frame.visor = {1, 0, 0, 0};
    compare("cracks", plain, r4_visor::dudv(plain, cracks, false), .1f, 0.f);
    device.frame.visor = {1, 0, 0, 1};
    const Image glass = r4_visor::dudv(plain, cracks, true);
    compare("reflection", plain, glass, .1f, 0.f);
    for (const auto& [amount, speed] : {std::pair{.3f, 1.f}, {.6f, .1f}, {1.f, 1.f}})
    {
        device.frame.visor = {1, amount, speed, 1};
        compare("drops " + std::to_string(amount), glass,
            r4_visor::drops(glass, amount, speed, Time), .01f, .05f);
    }
    // An anomaly distorts the image that the mask has changed already.
    const Image wet = r4_visor::drops(glass, 1.f, 1.f, Time);
    constexpr float Opacity = .6f * .99f;
    const float shift = (std::round(std::lerp(127.f / 255.f, 1.f, Opacity) * 255.f) - 127.f) /
        255.f * .05f * Image::Width;
    Image moved = wet;
    for (int y = 0; y != Image::Height; ++y)
    {
        for (int x = 0; x != Image::Width; ++x)
            moved.at(x, y) = wet.at(static_cast<int>(static_cast<float>(x) + .5f + shift), y);
    }
    device.add_draw(device.create_material(distortion), .3f, 0xffffffff,
        R5GameplayShaderFamily::RigidOpaque, r5_distortion_flags({}, R5TransparentKind::Particle));
    compare("distortion", wet, moved, .1f, .01f);
    Require(!device.core.fatal_failed(), "the visor was fatal");
}

void PictureSettingsMatchR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    device.set_environment(scene);
    std::vector<TextureHandle> pending;
    const auto shape = [&](const r4::Color& color, float depth,
                           const std::array<std::array<float, 2>, 3>& corners) {
        pending.push_back(device.create_solid(color));
        device.add_draw(device.create_material(pending.back()), depth,
            ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque, 0, corners);
    };
    shape({.4f, .5f, .7f}, .9f, {{{-1, -1}, {3, -1}, {-1, 3}}});
    shape({.9f, .3f, .1f}, .8f, {{{-.8f, -.7f}, {.6f, -.4f}, {-.3f, .8f}}});
    shape({.05f, .1f, .02f}, .7f, {{{.1f, -.9f}, {.9f, .3f}, {.3f, .9f}}});
    shape({1.f, .95f, .9f}, .6f, {{{-.9f, .5f}, {-.5f, .5f}, {-.7f, .95f}}});
    const auto ready = [&] {
        return std::ranges::all_of(pending,
            [&device](TextureHandle texture) { return device.core.sampled_image_ready(texture); });
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
        device.render_colors();
    Require(ready(), "the textures did not arrive");
    const Image plain = device.render_colors();

    constexpr float aspect = static_cast<float>(Image::Width) / Image::Height;
    const auto check = [&](const std::string& name, const R5PictureSettings& settings,
                           float smallest_change) {
        store_r4_corrections(settings, aspect, device.frame);
        const Image actual = device.render_colors();
        const Image expected = r4_combine_2(plain, settings);
        const float change = difference(expected, plain), error = difference(expected, actual);
        const std::string text = name + ": changes up to " + std::to_string(change) +
            ", largest error " + std::to_string(error);
        Log.write(text);
        Require(change >= smallest_change && error <= 1.6f, text);
    };
    // The bloom of these settings rounds to nothing.
    const auto with = [](auto change) {
        R5PictureSettings settings;
        settings.bloom_threshold = 0.f;
        settings.bloom_kernel = 1.f;
        settings.bloom_scale = .05f;
        change(settings);
        return settings;
    };
    check("stock settings", with([](R5PictureSettings&) {}), 0.f);
    Require(device.frame.renderer_settings1[1] == 1,
        "the bloom of stock Anomaly is visible only where the image is distorted");
    // The sliders for brightness, gamma, and contrast.
    check("r__exposure", with([](R5PictureSettings& s) { s.exposure = 1.6f; }), 20.f);
    check("r__gamma", with([](R5PictureSettings& s) { s.gamma = 1.8f; }), 20.f);
    check("r__saturation low", with([](R5PictureSettings& s) { s.saturation = .3f; }), 20.f);
    check("r__saturation high", with([](R5PictureSettings& s) { s.saturation = 1.7f; }), 20.f);
    check("r__color_grading", with([](R5PictureSettings& s) {
        s.exposure = 3.f;
        s.color_grading = {.9f, .1f, .4f};
    }), 20.f);
    check("vignette", with([](R5PictureSettings& s) { s.vignette = {.9f, .2f, .4f}; }), 20.f);
    check("Uncharted2 curve", with([](R5PictureSettings& s) {
        s.film_curve = true;
        s.film_gamma = .8f;
    }), 20.f);
    const R5PictureSettings all = with([](R5PictureSettings& s) {
        s.exposure = 1.3f;
        s.gamma = 1.2f;
        s.saturation = 1.4f;
        s.color_grading = {.3f, .2f, .6f};
        s.vignette = {.5f, .1f, .2f};
        s.film_curve = true;
        s.film_gamma = .9f;
    });
    check("all settings", all, 20.f);

    // The effects of the game work on the corrected picture.
    const R5ScreenEffects effects = {.gray = .4f, .duality = {.05f, .02f}};
    store_r4_screen_effects(effects, {Image::Width, Image::Height}, {1, 1}, {}, device.frame);
    const float error = difference(device.render_colors(),
        r4_postprocess(r4_combine_2(plain, all), effects, {.noise = {{}}}, 0));
    Require(error <= 2.1f, "effects on corrected colors are off by " + std::to_string(error));
    Require(!device.core.fatal_failed(), "picture settings were fatal");
}

void BloomMatchesR4()
{
    ColorDevice device;
    // Strong even light: the bright surface is far above white, the other dark.
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    scene.ambient = {2.5f, 2.f, 1.5f};
    device.set_environment(scene);
    r4::Scene lamp = scene, wall = scene;
    lamp.albedo = {1.f, .9f, .8f};
    wall.albedo = {.02f, .03f, .04f};
    lamp.hemi = wall.hemi = 1.f;
    lamp.depth = .8f;
    wall.depth = .9f;
    const std::array textures = {
        device.create_solid(wall.albedo), device.create_solid(lamp.albedo),
        device.create_solid({1.f, 127.f / 255.f, .8f}, false, .6f)};
    device.add_draw(device.create_material(textures[0]), wall.depth,
        ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque);
    device.add_draw(device.create_material(textures[1]), lamp.depth,
        ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque, 0,
        {{{-.3f, -.5f}, {.4f, -.2f}, {-.1f, .6f}}});
    const auto ready = [&] {
        return std::ranges::all_of(textures,
            [&device](TextureHandle texture) { return device.core.sampled_image_ready(texture); });
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !ready()); ++frame)
        device.render_colors();
    Require(ready(), "the textures did not arrive");
    const Image plain = device.render_colors();

    // rt_Generic_1: the light before the tone curve, over 9, in 8 bits.
    const auto bright_color = [](const r4::Scene& surface) {
        r4::Color color = r4::radiance(surface, {0.f, 0.f, surface.depth});
        for (float& channel : color)
            channel = std::round(r4::saturate(channel / 9.f) * 255.f) / 255.f;
        return color;
    };
    const r4::Color lamp_color = bright_color(lamp), wall_color = bright_color(wall);
    const auto bright = [&](int x, int y) {
        // Everything but the lamp is almost black.
        return plain.at(x, y)[0] > .5f ? lamp_color : wall_color;
    };

    // The alpha of the last one is 0, so only distorted areas show it.
    for (const std::string name : {"narrow", "wide", "hidden"})
    {
        const bool wide = name == "wide", hidden = name == "hidden";
        R5PictureSettings settings;
        settings.bloom_threshold = wide ? .4f : hidden ? 3.f : 0.f;
        settings.bloom_kernel = wide ? 6.f : 2.f;
        settings.bloom_scale = wide ? 1.4f : .9f;
        constexpr int size = 256;
        using Texels = std::vector<std::array<float, 4>>;
        const auto rounded = [](float value) {
            return std::round(r4::saturate(value) * 255.f) / 255.f;
        };
        // bloom_build.ps with the coordinates of phase_bloom.
        Texels texels(size * size);
        for (int y = 0; y != size; ++y)
        {
            for (int x = 0; x != size; ++x)
            {
                r4::Color sum = {};
                for (int tap = 0; tap != 4; ++tap)
                {
                    const float px = (static_cast<float>(x) + .5f * (tap % 2)) / size *
                        Image::Width;
                    const float py = (static_cast<float>(y) + .5f * (tap / 2)) / size *
                        Image::Height;
                    const int left = static_cast<int>(px), top = static_cast<int>(py);
                    for (int corner = 0; corner != 4; ++corner)
                    {
                        const float share =
                            (corner % 2 ? px - left : 1.f - (px - left)) *
                            (corner / 2 ? py - top : 1.f - (py - top));
                        const r4::Color color = bright(left + corner % 2, top + corner / 2);
                        for (std::size_t channel = 0; channel != 3; ++channel)
                            sum[channel] += .5f * share * color[channel];
                    }
                }
                texels[y * size + x] = {rounded(sum[0]), rounded(sum[1]), rounded(sum[2]),
                    rounded(sum[0] + sum[1] + sum[2] - settings.bloom_threshold)};
            }
        }
        for (const bool vertical : {false, true})
        {
            // CalcGauss_wave.
            const double kernel = settings.bloom_kernel *
                (vertical ? static_cast<double>(Image::Height) / Image::Width : 1.);
            std::array<double, 8> weights = {};
            for (const double radius : {kernel, kernel / 3.})
            {
                double total = 0.;
                for (int tap = -7; tap != 8; ++tap)
                    total += std::exp(-tap * tap / (2. * radius * radius));
                for (int tap = 0; tap != 8; ++tap)
                    weights[tap] += settings.bloom_scale *
                        std::exp(-tap * tap / (2. * radius * radius)) / total;
            }
            Texels filtered(texels.size());
            for (int y = 0; y != size; ++y)
            {
                for (int x = 0; x != size; ++x)
                {
                    const auto at = [&](int back) -> const std::array<float, 4>& {
                        return vertical ? texels[std::max(y - back, 0) * size + x] :
                            texels[y * size + std::max(x - back, 0)];
                    };
                    for (std::size_t channel = 0; channel != 4; ++channel)
                    {
                        double sum = weights[0] * at(0)[channel];
                        for (int tap = 1; tap != 8; ++tap)
                            sum += weights[tap] * .5 *
                                (at(2 * tap - 1)[channel] + at(2 * tap)[channel]);
                        filtered[y * size + x][channel] = rounded(static_cast<float>(sum));
                    }
                }
            }
            texels = std::move(filtered);
        }
        const auto bloom_at = [&](float x, float y) {
            const float px = x / Image::Width * size - .5f;
            const float py = y / Image::Height * size - .5f;
            const int left = static_cast<int>(std::floor(px)),
                top = static_cast<int>(std::floor(py));
            std::array<float, 4> color = {};
            for (int corner = 0; corner != 4; ++corner)
            {
                const float share = (corner % 2 ? px - left : 1.f - (px - left)) *
                    (corner / 2 ? py - top : 1.f - (py - top));
                const auto& texel = texels[std::clamp(top + corner / 2, 0, size - 1) * size +
                    std::clamp(left + corner % 2, 0, size - 1)];
                for (std::size_t channel = 0; channel != 4; ++channel)
                    color[channel] += share * texel[channel];
            }
            return color;
        };
        // The distortion mask, in 8 bits as well: how far it moves the image
        // to the right, and how much of the bloom it mixes in.
        constexpr float Opacity = .6f * .99f;
        const float shift = (rounded(std::lerp(127.f / 255.f, 1.f, Opacity)) - 127.f / 255.f) *
            .05f * Image::Width;
        const float mixed = rounded(.8f * Opacity);
        const auto picture = [&](bool distorts) {
            Image source = plain, glow, blurred;
            for (int y = 0; y != Image::Height; ++y)
            {
                for (int x = 0; x != Image::Width; ++x)
                {
                    float position = static_cast<float>(x) + .5f;
                    if (distorts)
                    {
                        // The view depth is the same everywhere with this
                        // camera, so nothing blocks the distortion.
                        position += shift;
                        source.at(x, y) = plain.at(
                            std::min(static_cast<int>(position), Image::Width - 1), y);
                    }
                    const auto color = bloom_at(position, static_cast<float>(y) + .5f);
                    for (std::size_t channel = 0; channel != 3; ++channel)
                    {
                        glow.at(x, y)[channel] = color[channel] * color[3];
                        blurred.at(x, y)[channel] = color[channel] * 9.f;
                    }
                }
            }
            Image result = r4_combine_2(source, settings, &glow);
            for (std::size_t index = 0; distorts && index != result.pixels.size(); ++index)
            {
                for (std::size_t channel = 0; channel != 3; ++channel)
                    result.pixels[index][channel] = r4::saturate(std::lerp(
                        result.pixels[index][channel], blurred.pixels[index][channel], mixed));
            }
            return result;
        };

        store_r4_corrections(
            settings, static_cast<float>(Image::Width) / Image::Height, device.frame);
        // The brightness of a frame reaches the picture of the same frame.
        const Image actual = device.render_colors();
        const Image expected = picture(false);
        const float change = difference(expected, plain), error = difference(expected, actual);
        const std::string text = name + " bloom: changes up to " + std::to_string(change) +
            ", largest error " + std::to_string(error);
        Log.write(text);
        // Color and alpha each round three times and are then multiplied, so one
        // step more or less at the start becomes up to three.
        Require((hidden ? change == 0.f : change >= 20.f) && error <= 3.1f, text);

        device.add_draw(device.create_material(textures[2]), .3f, 0xffffffff,
            R5GameplayShaderFamily::RigidOpaque,
            r5_distortion_flags({}, R5TransparentKind::Particle));
        Image distorted = device.render_colors();
        device.draws.pop_back();
        Image expected_distorted = picture(true);
        // R5 repeats the last column where R4 reads black.
        for (int y = 0; y != Image::Height; ++y)
        {
            for (int x = Image::Width - 6; x != Image::Width; ++x)
                distorted.at(x, y) = expected_distorted.at(x, y) = {};
        }
        const float distorted_error = difference(expected_distorted, distorted);
        Log.write("largest error with distortion " + std::to_string(distorted_error));
        // The same three steps as above, which count nine times in the mask.
        Require(distorted_error <= 3.1f * std::lerp(1.f, 9.f, mixed),
            name + " bloom in the distortion mask is off by " + std::to_string(distorted_error));
    }

    // R4 reads an unbound texture for r2_ls_bloom_fast.
    R5PictureSettings fast;
    fast.fast_bloom = true;
    store_r4_corrections(fast, 16.f / 9.f, device.frame);
    Require(difference(device.render_colors(), plain) == 0.f, "fast bloom is black in R4");
    Require(!device.core.fatal_failed(), "bloom was fatal");
}

// R4 blends each particle into an 8-bit target, so a bright stack stops at white
// before the next sprite covers it.
void ParticlesClampOverTheToneMappedScene()
{
    ColorDevice device;
    const Pixel pixel;
    const r4::Scene scene = DaylightScene();
    device.set_environment(scene);
    device.set_surface(scene);
    const SampledOpaqueMaterialHandle white =
        device.create_material(device.create_solid({1.f, 1.f, 1.f}));
    const auto add = [&](float depth, std::uint32_t argb, R5DrawBlend blend) {
        device.add_draw(white, depth, argb, R5GameplayShaderFamily::Particle,
            r5_ordered_draw_flags(R5OrderedStream::Transparent, blend));
    };
    r4::Color expected = r4::surface(scene, pixel.position(scene.depth));
    const r4::Color fire = {1.f, 128.f / 255.f, 32.f / 255.f};
    const r4::Color smoke = {51.f / 255.f, 64.f / 255.f, 77.f / 255.f};
    for (const float depth : {.4f, .35f, .3f})
    {
        add(depth, 0xc0ff8020u, R5DrawBlend::AlphaAdd);
        for (std::size_t channel = 0; channel != 3; ++channel)
            expected[channel] = r4::saturate(expected[channel] + fire[channel] * 192.f / 255.f);
    }
    device.expect("stacked fire", pixel, expected);
    add(.25f, 0x8033404du, R5DrawBlend::Alpha);
    for (std::size_t channel = 0; channel != 3; ++channel)
        expected[channel] = std::lerp(expected[channel], smoke[channel], 128.f / 255.f);
    device.expect("smoke over stacked fire", pixel, expected);
}

void SkyAndCloudsMatchR4()
{
    ColorDevice device;
    r4::Scene scene;
    scene.sky_color = {.9f, .7f, .5f};
    device.set_environment(scene);

    // Straight ahead at height h, R4's box samples the +Z face at 2h - 1.
    const std::vector<std::array<float, 4>> rows = {
        {.1f, .2f, .3f, 1.f}, {.3f, .5f, .2f, 1.f}, {.6f, .3f, .9f, 1.f}, {1.f, .8f, .4f, 1.f}};
    device.images.sky_textures.fill(device.create_texture(rows, true));
    float exposure = 1.f;
    const auto sky_at = [&](const Pixel& pixel) {
        const float row = (1.f - (pixel.position(1.f)[1] * 2.f - 1.f)) * .5f * 4.f - .5f;
        const auto first = static_cast<std::size_t>(row);
        r4::Color texel;
        for (std::size_t channel = 0; channel != 3; ++channel)
            texel[channel] = std::lerp(rows[first][channel], rows[first + 1][channel],
                row - static_cast<float>(first));
        return r4::sky(texel, scene.sky_color, exposure);
    };
    const Pixel low{160, 112};
    const Pixel high{160, 134};
    device.expect("low sky", low, sky_at(low));
    device.expect("high sky", high, sky_at(high));

    // clouds.vs and clouds.ps: no tone mapping, blended over the mapped sky.
    const r4::Color cloud = {.3f, .4f, .5f};
    constexpr float cloud_alpha = .4f;
    device.images.cloud_textures.fill(device.create_solid(cloud, false, cloud_alpha));
    device.frame.clouds_color = {.6f, .5f, .4f, .8f};
    r4::Color direction = high.position(1.f);
    direction = {direction[0] / 10.f, direction[1] / .4f, direction[2] / 10.f};
    const float height = direction[1] / std::sqrt(r4::dot(direction, direction));
    const float alpha = std::min(1.f, .8f * std::pow(height, 25.f) * cloud_alpha * 2.f);
    const auto clouds = [&] {
        r4::Color result = sky_at(high);
        for (std::size_t channel = 0; channel != 3; ++channel)
            result[channel] = std::lerp(result[channel],
                device.frame.clouds_color[channel] * cloud[channel] * 2.f * exposure, alpha);
        return result;
    };
    device.expect("clouds", high, clouds());

    // effects_sun.ps, between the sky and the clouds. The sprite covers 32 x 40
    // pixels around the point, which lies in the second row of the texture.
    const std::vector<std::array<float, 4>> sun_rows = {
        {.1f, .1f, .9f, .9f}, {.8f, .4f, .2f, .5f}, {.1f, .9f, .1f, .9f}, {.9f, .1f, .1f, .9f}};
    device.images.sun_disc = device.create_texture(sun_rows);
    const r4::Color center = Pixel{160, 139}.position(1.f);
    device.frame.sun_disc = {center[0], center[1], 16.f / 160.f, 20.f / 90.f};
    device.frame.sun_disc_color = {.9f, .8f, .7f, .6f};
    r4::Color with_sun = sky_at(high);
    for (std::size_t channel = 0; channel != 3; ++channel)
    {
        with_sun[channel] = r4::saturate(with_sun[channel] + sun_rows[1][channel] *
            device.frame.sun_disc_color[channel] * sun_rows[1][3] * .6f);
        with_sun[channel] = std::lerp(with_sun[channel],
            device.frame.clouds_color[channel] * cloud[channel] * 2.f, alpha);
    }
    device.expect("sun behind clouds", high, with_sun);
    const std::array<float, 4> clouds_color = std::exchange(device.frame.clouds_color, {});
    device.expect("beside the sun", low, sky_at(low));
    device.frame.clouds_color = clouds_color;
    device.frame.sun_disc_color = {};

    // MiddleGray.x / (luminance * 0 + 1), so this is the exposure itself.
    exposure = .5f;
    device.frame.display_parameters[0] = exposure;
    device.expect("clouds at half exposure", high, clouds());
    device.frame.clouds_color = {};
    device.expect("low sky at half exposure", low, sky_at(low));
}

// Follows R4's exposure through every frame. The scene has one color: a surface,
// or the sky when nothing is drawn. A second scene may cover the left half.
struct ExposureRun
{
    ExposureRun(ColorDevice& target, const r4::Scene& scene) : device(target), right(scene) {}

    // Holds the initial scale until the textures have arrived.
    void settle(const std::string& name)
    {
        device.frame.display_parameters = {1.f, 0.f, 1.f, 0.f};
        device.expect(name, pixel, color());
    }
    r4::Color color() const
    {
        r4::Scene scene = right;
        scene.exposure = exposure.applied;
        return device.draws.empty() ? r4::sky(scene.sky, scene.sky_color, scene.exposure) :
            r4::surface(scene, pixel.position(scene.depth));
    }
    float luminance() const
    {
        if (device.draws.empty())
        {
            // sky2.ps divides the color after its tone curve, before any clamp.
            r4::Color bright;
            for (std::size_t channel = 0; channel != 3; ++channel)
                bright[channel] = r4::tonemap_unclamped(right.sky[channel] *
                    right.sky_color[channel] * 1.7f * exposure.applied) / 9.f;
            return r4::luminance(bright);
        }
        const auto of = [&](const r4::Scene& scene) {
            r4::Color bright = r4::radiance(scene, pixel.position(scene.depth));
            for (float& channel : bright)
                channel *= exposure.applied / 9.f;
            return r4::luminance(bright);
        };
        return left ? (of(right) + of(*left)) / 2.f : of(right);
    }
    // Frames that show no world keep the scale. The first of them still takes in
    // the last picture, so the next picture has nothing new to adapt to.
    void run_without_world(int frames)
    {
        exposure.adapt(luminance(), device.frame.display_parameters);
        adapted = true;
        device.world = false;
        for (int frame = 0; frame != frames; ++frame)
            device.render_pixel(pixel);
        device.world = true;
    }
    void step(const std::string& name)
    {
        if (!std::exchange(adapted, false))
            exposure.adapt(luminance(), device.frame.display_parameters);
        const std::array<int, 3> actual = device.render_pixel(pixel);
        const r4::Color expected = color();
        Require(ColorDevice::matches(actual, expected), name + ", scale " +
            std::to_string(exposure.applied) + ": R4 writes " + ColorDevice::describe(expected) +
            ", R5 wrote " + std::to_string(actual[0]) + " " + std::to_string(actual[1]) + " " +
            std::to_string(actual[2]));
        Log.write(name + ": scale " + std::to_string(exposure.applied) + " matches R4");
    }
    void run(const std::string& name, int frames)
    {
        for (int frame = 0; frame != frames; ++frame)
            step(name + " frame " + std::to_string(frame));
    }

    ColorDevice& device;
    r4::Scene right;
    const r4::Scene* left = nullptr;
    r4::Exposure exposure;
    bool adapted = false;
    // In the right half, whatever the window size.
    Pixel pixel{180, 60};
};

void ExposureAdaptsLikeR4()
{
    // Anomaly's settings: r2_tonemap_middlegray 1.5, _lowlum 0.5, _amount 1. The
    // weight is what r2_tonemap_adaptation 10 settles to at 60 frames a second.
    constexpr std::array<float, 4> anomaly = {1.5f, 1.f, .5f, 1.f / 6.f};
    r4::Scene dark = DaylightScene();
    dark.sun_color = {};
    dark.hemi = .15f;
    r4::Scene bright = dark;
    // Ambient light, because the sun leaves view-dependent highlights.
    bright.ambient = {1.5f, 1.4f, 1.2f};

    ColorDevice device;
    device.set_environment(dark);
    // Soft water stays on in frames without a world, which must not count.
    device.frame.renderer_settings0[2] = 1;
    device.set_surface(dark);
    ExposureRun run(device, dark);
    run.settle("initial exposure");
    device.frame.display_parameters = anomaly;
    run.run("dark room", 30);
    Require(run.exposure.applied > 1.5f, "a dark room must end up brighter than unadapted");

    // Leaving the room: the same surfaces in daylight.
    device.frame.environment_ambient = {3.f, 2.8f, 2.4f, 0.f};
    device.set_surface(bright);
    run.right = bright;
    // The new material shows its fallback texture first, so do not adapt to it.
    device.frame.display_parameters[3] = 0.f;
    run.exposure.applied = run.exposure.latest;
    device.expect("daylight at the old exposure", run.pixel, run.color());
    device.frame.display_parameters = anomaly;
    run.run("daylight", 30);
    Require(run.exposure.applied < .9f, "daylight must end up darker than unadapted");

    // Pause: the easing weight fades to zero and nothing moves.
    device.frame.display_parameters[3] = 0.f;
    run.run("pause", 3);

    // The menu replaces the graph, and a level load shows frames without a world.
    device.frame.display_parameters = {1.f, 0.f, 1.f, .25f};
    run.run("before the menu", 2);
    device.graph_path = "r5/rendergraphs/bootstrap.json";
    device.publish_graph();
    device.world = false;
    for (int frame = 0; frame != 3; ++frame)
        device.render_pixel(run.pixel);
    device.graph_path = GameplayGraph;
    device.publish_graph();
    run.run_without_world(3);
    run.run("after the menu", 4);

    device.window = ResizedWindow;
    RequireStatus(device.core.begin_frame(device.window), Status::SwapchainRecreated,
        "the window did not resize");
    device.publish_graph();
    device.frame.resolution_and_inverse = {200.f, 120.f, 1.f / 200.f, 1.f / 120.f};
    run.run("after a resize", 4);
}

void ExposureAveragesTheWholeImage()
{
    r4::Scene wall = DaylightScene();
    wall.sun_color = {};
    wall.hemi = .3f;
    r4::Scene lamp = wall;
    lamp.albedo = {1.f, .9f, .7f};
    lamp.emissive = 1.f;
    ColorDevice device;
    device.set_environment(wall);
    device.set_surface(wall);
    R4SurfaceLighting lighting;
    lighting.emissive_light = lamp.emissive;
    device.add_draw(device.core.create_sampled_opaque_material(device.create_solid(lamp.albedo),
            {}, R4MaterialRecipe::Emissive, {}, lighting), .4f,
        ColorDevice::normal_hemi(lamp.hemi), R5GameplayShaderFamily::RigidOpaque, 0,
        {{{0, -20}, {0, 20}, {-20, 0}}});
    ExposureRun run(device, wall);
    run.settle("wall beside a lamp");
    device.expect("lamp", Pixel{40, 60}, [&] {
        r4::Scene scene = lamp;
        scene.exposure = run.exposure.applied;
        return r4::surface(scene, Pixel{40, 60}.position(scene.depth));
    }());
    run.left = &lamp;
    device.frame.display_parameters = {1.5f, 1.f, .5f, .3f};
    run.run("half lit", 20);
}

void ExposureFollowsTheSkyLikeR4()
{
    r4::Scene scene;
    // The dim blue channel shows the scale while the others are clamped. All
    // values are exact in 8 bits, because the feedback amplifies a rounding step.
    scene.sky = {1.f, .8f, .2f};
    scene.sky_color = {1.f, 1.f, 1.f};
    ColorDevice device;
    device.set_environment(scene);
    ExposureRun run(device, scene);
    run.settle("sky at the initial exposure");
    // A high middle gray keeps the curve above 1, where R4 clamps the picture
    // but not the image that it averages.
    device.frame.display_parameters = {3.5f, 1.f, .5f, .25f};
    run.run("bright sky", 12);
}

UiDraw FullscreenUi(ColorDevice& device, TextureHandle texture, std::uint32_t argb)
{
    static std::array<VertexTL, 3> vertices;
    static constexpr std::array<std::uint32_t, 3> indices = {0, 1, 2};
    for (std::size_t corner = 0; corner != vertices.size(); ++corner)
        vertices[corner] = {{corner == 1 ? 640.f : 0.f, corner == 2 ? 360.f : 0.f, 0.f, 1.f},
            argb, {}};
    UiDraw draw;
    draw.pipeline = device.core.bootstrap_ui_pipeline(UiTopology::TriangleList);
    draw.texture = texture;
    draw.scissor = {0, 0, Window.pixel_extent.width, Window.pixel_extent.height};
    draw.vertices = vertices.data();
    draw.vertex_count = vertices.size();
    draw.indices = indices.data();
    draw.index_count = indices.size();
    return draw;
}

// r5_enlarged_scene of fullscreen_copy.hlsl, one texel after the other. Texels have three
// channels from 0 to 1.
std::array<double, 3> enlarged(const std::vector<std::array<float, 3>>& scene, int width, int height,
    double x, double y)
{
    const auto texel = [&](int column, int row) -> const std::array<float, 3>& {
        return scene[std::clamp(row, 0, height - 1) * width + std::clamp(column, 0, width - 1)];
    };
    const auto green = [&](int column, int row) -> double { return texel(column, row)[1]; };
    const int left = static_cast<int>(std::floor(x)), top = static_cast<int>(std::floor(y));
    double across = 0, upright = 0, both = 0;
    std::array<double, 3> low = {1, 1, 1}, high = {};
    for (int row = top; row != top + 2; ++row)
    {
        for (int column = left; column != left + 2; ++column)
        {
            const double share = (1 - std::abs(x - column)) * (1 - std::abs(y - row));
            const double slope_x = green(column + 1, row) - green(column - 1, row);
            const double slope_y = green(column, row + 1) - green(column, row - 1);
            across += share * slope_x * slope_x;
            upright += share * slope_y * slope_y;
            both += share * slope_x * slope_y;
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                low[channel] = std::min<double>(low[channel], texel(column, row)[channel]);
                high[channel] = std::max<double>(high[channel], texel(column, row)[channel]);
            }
        }
    }
    const double clarity = std::hypot(across - upright, 2 * both) / (across + upright + .001);
    const double angle = .5 * std::atan2(2 * both, across - upright);
    const double shorter = 1 - .6 * std::pow(clarity, 3);
    std::array<double, 3> color = {};
    double total = 0;
    for (int row = top - 1; row != top + 3; ++row)
    {
        for (int column = left - 1; column != left + 3; ++column)
        {
            const double right = column - x, down = row - y;
            const double beyond = right * std::cos(angle) + down * std::sin(angle);
            const double along = down * std::cos(angle) - right * std::sin(angle);
            const double window = std::max(0., 1 - (right * right + down * down) / 4);
            const double weight =
                std::pow(window, 3) * (1 - beyond * beyond - shorter * along * along);
            total += weight;
            for (std::size_t channel = 0; channel != 3; ++channel)
                color[channel] += weight * texel(column, row)[channel];
        }
    }
    for (std::size_t channel = 0; channel != 3; ++channel)
        color[channel] = std::clamp(color[channel] / total, low[channel], high[channel]);
    return color;
}

void TheSceneCanBeSmallerThanTheScreen()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    scene.sun_color = {};
    std::vector<TextureHandle> textures;
    const auto shape = [&](const r4::Color& color, float depth,
                           const std::array<std::array<float, 2>, 3>& corners) {
        textures.push_back(device.create_solid(color));
        device.add_draw(device.create_material(textures.back()), depth,
            ColorDevice::normal_hemi(1.f), R5GameplayShaderFamily::RigidOpaque, 0, corners);
    };
    device.set_environment(scene);
    shape({.2f, .2f, .3f}, .9f, {{{-1, -1}, {3, -1}, {-1, 3}}});
    // Edges in many directions, thin lines, and the edge of the screen.
    shape({.9f, .5f, .2f}, .8f, {{{-1.f, -1.f}, {-.1f, -.83f}, {-.9f, -.2f}}});
    shape({.3f, .8f, .4f}, .7f, {{{.05f, -.9f}, {.09f, .3f}, {.45f, -.88f}}});
    shape({.9f, .9f, .8f}, .6f, {{{.5f, -.9f}, {1.f, -.1f}, {.5f, -.1f}}});
    shape({.95f, .95f, .1f}, .3f, {{{-.3f, .3f}, {.95f, .52f}, {-.3f, .32f}}});
    for (int index = 0; index != 24; ++index)
    {
        const float left = -.96f + .036f * static_cast<float>(index);
        shape({.8f, .9f, .7f}, .2f, {{{left, .5f}, {left + .02f, .5f}, {left + .03f, .99f}}});
    }
    // An interface with an edge that shows its resolution.
    textures.push_back(device.create_solid({.8f, .6f, .4f}));
    UiDraw ui = FullscreenUi(device, textures.back(), 0xffffffffu);
    const std::array<VertexTL, 3> vertices = {
        {{{0.f, 0.f, 0.f, 1.f}}, {{130.f, 7.f, 0.f, 1.f}}, {{20.f, 90.f, 0.f, 1.f}}}};
    ui.vertices = vertices.data();
    device.ui = &ui;

    const auto resize = [&device](std::uint32_t percent) {
        if (device.core.set_render_scale(percent))
            device.publish_graph();
        const PixelExtent size = device.core.scene_extent();
        const auto width = static_cast<float>(size.width), height = static_cast<float>(size.height);
        device.frame.resolution_and_inverse = {width, height, 1.f / width, 1.f / height};
        return size;
    };
    const auto captured = [&device](const char* source) {
        device.core.request_capture();
        device.render_image();
        std::vector<CapturedImage> images;
        Require(device.core.take_capture(images), "no capture");
        const auto image = std::ranges::find(images, std::string_view(source), &CapturedImage::source);
        Require(image != images.end(), std::string(source) + " is not in the capture");
        return *image;
    };
    for (int frame = 0; frame != 500 && (frame < 4 || !std::ranges::all_of(textures,
             [&](TextureHandle texture) { return device.core.sampled_image_ready(texture); })); ++frame)
        device.render_image();

    Require(resize(100).width == Image::Width, "the scene of 100 % has another size");
    const Image full = device.render_colors();
    const CapturedImage interface = captured("gameplay_pda.color");
    for (const auto& [percent, width, height] : {std::tuple{77u, 246, 139}, {67u, 214, 121}, {50u, 160, 90}})
    {
        const std::string name = "scene of " + std::to_string(percent) + " %";
        const PixelExtent size = resize(percent);
        Require(size.width == static_cast<std::uint32_t>(width) &&
                size.height == static_cast<std::uint32_t>(height), name + ": wrong size");
        const Image actual = device.render_colors();
        const CapturedImage image = captured("gameplay_lighting.sceneColor");
        Require(image.extent.width == size.width && image.extent.height == size.height,
            name + ": the images of the scene have another size");
        std::vector<std::array<float, 3>> texels;
        for (std::size_t offset = 0; offset != image.bytes.size(); offset += 4)
        {
            texels.push_back({std::to_integer<int>(image.bytes[offset]) / 255.f,
                std::to_integer<int>(image.bytes[offset + 1]) / 255.f,
                std::to_integer<int>(image.bytes[offset + 2]) / 255.f});
        }
        const CapturedImage scaled_interface = captured("gameplay_pda.color");
        Require(scaled_interface.extent.width == Window.pixel_extent.width &&
                scaled_interface.bytes == interface.bytes, name + ": the interface changed");
        int covered = 0, wrong = 0, changed = 0;
        float largest = 0;
        for (int y = 0; y != Image::Height; ++y)
        {
            for (int x = 0; x != Image::Width; ++x)
            {
                // The interface is opaque or absent.
                const std::size_t alpha = (std::size_t{static_cast<unsigned>(y)} * Image::Width + x) * 4 + 3;
                const bool is_interface = interface.bytes[alpha] != std::byte{};
                covered += is_interface;
                const auto expected = enlarged(texels, width, height,
                    (x + .5) * width / Image::Width - .5, (y + .5) * height / Image::Height - .5);
                float error = 0.f, change = 0.f;
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    const float value = actual.at(x, y)[channel];
                    change = std::max(change, std::abs(value - full.at(x, y)[channel]));
                    error = std::max(error, is_interface ? std::abs(value - full.at(x, y)[channel]) :
                        std::abs(value - static_cast<float>(expected[channel])));
                }
                largest = std::max(largest, error);
                wrong += error > 1.1f / 255.f;
                changed += change > 8.f / 255.f;
            }
        }
        const std::string result = name + ": " + std::to_string(covered) + " pixels of the interface, " +
            std::to_string(changed) + " changed, " + std::to_string(wrong) + " wrong, by up to " +
            std::to_string(largest * 255.f);
        Log.write(result);
        Require(covered > 1000 && changed > 500 && wrong == 0, result);
    }
    resize(100);
    Require(device.render_colors().pixels == full.pixels, "the picture of 100 % did not come back");

    // The menu has no scene, and its interface keeps its size as well.
    device.core.set_render_scale(50);
    device.graph_path = "r5/rendergraphs/bootstrap.json";
    device.publish_graph();
    Require(device.core.scene_extent().width == Window.pixel_extent.width, "the menu became smaller");
    Require(!device.core.fatal_failed(), "a scaled scene was fatal");
}

// A texture that has not arrived, or never will, must not turn its surface white.
void TexturesThatAreNotThereAreNeverWhite()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    device.set_environment(scene);
    const auto brightness = [](const ScreenshotImage& image) {
        const std::size_t center =
            (std::size_t{image.extent.height / 2} * image.extent.width + image.extent.width / 2) * 4;
        return int(image.pixels[center]) + image.pixels[center + 1] + image.pixels[center + 2];
    };
    const auto show = [&](TextureHandle texture) {
        device.draws.clear();
        device.add_draw(device.create_material(texture), scene.depth,
            ColorDevice::normal_hemi(scene.hemi), R5GameplayShaderFamily::RigidOpaque);
        return device.render_image();
    };
    const TextureHandle white = device.create_solid({1.f, 1.f, 1.f});
    Require(device.core.sampled_image_loading(white) && !device.core.sampled_image_ready(white),
        "a queued texture does not count as loading");
    // The exposure settles as well.
    ScreenshotImage expected;
    for (int frame = 0; frame != 60; ++frame)
        expected = show(white);
    Require(!device.core.sampled_image_loading(white) && device.core.sampled_image_ready(white),
        "a texture still loads after its arrival");

    const TextureHandle late = device.reserve_texture();
    const ScreenshotImage waiting = show(late);
    Require(device.core.sampled_image_loading(late), "a reserved texture does not count as loading");
    Require(brightness(waiting) * 2 < brightness(expected) && brightness(waiting) > 0,
        "the placeholder is " + std::to_string(brightness(waiting)) + ", and white is " +
            std::to_string(brightness(expected)));

    // A file that does not exist, and an upload that fails on the worker.
    const TextureHandle missing = device.reserve_texture();
    Require(device.core.fail_sampled_image(missing) && !device.core.sampled_image_loading(missing),
        "a missing texture would load forever");
    Require(brightness(show(missing)) * 2 < brightness(expected), "a missing texture is white");
    const TextureHandle broken = device.reserve_texture();
    device.wait_for_upload_fault(broken, VK_ERROR_OUT_OF_DEVICE_MEMORY);
    show(broken);
    Require(!device.core.sampled_image_loading(broken) && !device.core.sampled_image_ready(broken),
        "a failed upload would load forever");

    // The same material shows the texture as soon as it is there.
    device.enqueue_texture(late);
    ScreenshotImage arrived;
    for (int frame = 0; frame != 60 && !device.core.sampled_image_ready(late); ++frame)
        arrived = show(late);
    arrived = show(late);
    Require(brightness(arrived) > brightness(waiting) * 2, "a late texture did not appear");

    // The UI leaves a picture out until it has loaded.
    const ScreenshotImage without = show(white);
    const UiDraw icon = FullscreenUi(device, device.reserve_texture(), 0xffffffffu);
    device.ui = &icon;
    Require(std::abs(brightness(device.render_image()) - brightness(without)) <= 6,
        "a UI texture was shown before it had loaded");
}

// The UI of the 3D PDA appears on its screen, as pda_overlay.ps shows it, and
// nowhere else.
void PdaScreenMatchesR4()
{
    ColorDevice device;
    r4::Scene scene = DaylightScene();
    device.set_environment(scene);
    const std::array textures = {device.create_solid({.6f, .4f, .2f}),
        device.create_solid({1.f, 1.f, 1.f})};
    device.add_draw(device.create_material(textures[0]), .9f, ColorDevice::normal_hemi(1.f),
        R5GameplayShaderFamily::RigidOpaque);
    for (int frame = 0; frame != 500 && (frame < 4 ||
             !std::ranges::all_of(textures, [&device](TextureHandle texture) {
                 return device.core.sampled_image_ready(texture); })); ++frame)
        device.render_colors();
    const Image wall = device.render_colors();

    // Each screen pixel shows the same pixel of the PDA image.
    device.add_draw(device.create_material(textures[1]), .5f, ColorDevice::normal_hemi(1.f),
        R5GameplayShaderFamily::RigidOpaque, r5_ordered_shader_flags("pda_overlay"),
        {{{-1.f, -.8f}, {.9f, -.8f}, {-1.f, .9f}}});
    for (R5CanonicalVertex& vertex : device.triangles.back())
        vertex.uv0 = {(vertex.position[0] + 1.f) / 2.f, (vertex.position[1] + 1.f) / 2.f};
    const auto covered = [](int x, int y) {
        const float across = ((x + .5f) / 160.f - 1.f + 1.f) / 1.9f;
        const float down = ((y + .5f) / 90.f - 1.f + .8f) / 1.7f;
        return std::min({across, down, 1.f - across - down});
    };
    Require(difference(device.render_colors(), wall) == 0.f,
        "the screen of the PDA must be invisible while it is off");
    device.frame.pda_screen = {1.f, 0.f, 1.f, 0.f};
    const Image black = device.render_colors();
    Require(difference(black, wall) > .1f, "a screen without a picture is not black");

    // A different gradient in each channel, over a part of black.
    static constexpr std::array<std::array<int, 3>, 3> Corners = {
        {{230, 102, 128}, {102, 179, 51}, {179, 178, 230}}};
    constexpr int Alpha = 224;
    std::array<VertexTL, 4> vertices;
    for (std::size_t corner = 0; corner != vertices.size(); ++corner)
    {
        std::uint32_t argb = Alpha;
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const int value = Corners[0][channel] +
                (corner % 2 ? Corners[1][channel] - Corners[0][channel] : 0) +
                (corner / 2 ? Corners[2][channel] - Corners[0][channel] : 0);
            argb = argb << 8 | static_cast<std::uint32_t>(value);
        }
        vertices[corner] = {
            {corner % 2 ? 320.f : 0.f, corner / 2 ? 180.f : 0.f, 0.f, 1.f}, argb, {}};
    }
    constexpr std::array<std::uint32_t, 6> indices = {0, 1, 2, 2, 1, 3};
    UiDraw pda = FullscreenUi(device, textures[1], 0);
    pda.vertices = vertices.data();
    pda.vertex_count = vertices.size();
    pda.indices = indices.data();
    pda.index_count = indices.size();
    device.pda = &pda;
    const auto pda_image = [](int x, int y) {
        x = (x + Image::Width) % Image::Width;
        y = (y + Image::Height) % Image::Height;
        r4::Color color;
        for (std::size_t channel = 0; channel != 3; ++channel)
        {
            const float left = static_cast<float>(Corners[0][channel]);
            const float value = left + (Corners[1][channel] - left) * (x + .5f) / Image::Width +
                (Corners[2][channel] - left) * (y + .5f) / Image::Height;
            color[channel] = value / 255.f * Alpha / 255.f;
        }
        return color;
    };

    // The regular UI still covers everything.
    UiDraw ui = FullscreenUi(device, textures[1], 0xff4080c0u);
    ui.scissor = {0, 0, 24, 180};
    const auto check = [&](const std::string& name) {
        const Image actual = device.render_colors();
        const auto& [opacity, disturbance, brightness, unused] = device.frame.pda_screen;
        const float time = device.frame.time_and_frame[0];
        const auto random = [](float value) {
            const float scaled = std::cos(value) * 343.42f;
            return scaled - std::floor(scaled);
        };
        float error = 0.f, change = 0.f;
        std::string worst;
        for (int y = 0; y != Image::Height; ++y)
        {
            for (int x = 0; x != Image::Width; ++x)
            {
                const float inside = covered(x, y);
                // Between these, only part of the pixels is disturbed.
                if (std::abs(inside) < .01f ||
                    (disturbance != 0.f && x >= Image::Width / 10 - 1 && x < 220))
                    continue;
                r4::Color expected = {wall.at(x, y)[0], wall.at(x, y)[1], wall.at(x, y)[2]};
                if (inside > 0.f)
                {
                    r4::Color image = pda_image(x, y);
                    if (disturbance != 0.f && x < Image::Width / 10)
                    {
                        const float flicker = .0255f * std::sin(time * 42.f);
                        const r4::Color other = {
                            pda_image(x - 32, y + 72)[2] * random(std::sin(time * .33f)),
                            pda_image(x - 64, y + 54)[1] * random(std::sin(time * .66f)),
                            pda_image(x - 96, y + 36)[0] * random(std::sin(time * .99f))};
                        for (std::size_t channel = 0; channel != 3; ++channel)
                            image[channel] = std::lerp(image[channel],
                                image[channel] * other[channel] + flicker, disturbance);
                    }
                    for (std::size_t channel = 0; channel != 3; ++channel)
                        expected[channel] = r4::saturate(std::lerp(expected[channel],
                            image[channel] * brightness, opacity * brightness));
                }
                if (device.ui && x < 24)
                    expected = {64.f / 255.f, 128.f / 255.f, 192.f / 255.f};
                for (std::size_t channel = 0; channel != 3; ++channel)
                {
                    const float difference =
                        std::abs(expected[channel] - actual.at(x, y)[channel]) * 255.f;
                    if (difference > error)
                    {
                        error = difference;
                        worst = " at " + std::to_string(x) + "," + std::to_string(y) +
                            ": expected " + ColorDevice::describe(expected) + "actual " +
                            ColorDevice::describe({actual.at(x, y)[0], actual.at(x, y)[1],
                                actual.at(x, y)[2]});
                    }
                    change = std::max(change,
                        std::abs(expected[channel] - wall.at(x, y)[channel]) * 255.f);
                }
            }
        }
        const std::string text = "PDA " + name + ": changes up to " + std::to_string(change) +
            ", largest error " + std::to_string(error) + worst;
        Log.write(text);
        Require(change > 20.f && error <= 1.6f, text);
    };
    device.frame.pda_screen = {1.f, 0.f, 1.f, 0.f};
    check("screen");
    device.frame.pda_screen = {.7f, 0.f, .6f, 0.f};
    check("screen that fades and saves power");
    device.ui = &ui;
    check("screen under the UI");
    device.ui = nullptr;
    device.frame.pda_screen = {1.f, .8f, 1.f, 0.f};
    // The flicker is strong in all channels now.
    device.frame.time_and_frame[0] = 18.4f;
    check("screen in a psi storm");

    // Its UI closes before the screen fades.
    device.pda = nullptr;
    device.replays_pda = true;
    device.frame.pda_screen = {.8f, 0.f, 1.f, 0.f};
    for (int frame = 0; frame != 4; ++frame)
        check("screen after its UI has closed");

    // Without the screen, nothing clears its image, and then the interface uses it.
    device.replays_pda = false;
    device.ui = &ui;
    const R5GameplayDrawInput screen = device.draws.back();
    device.draws.pop_back();
    for (int frame = 0; frame != 3; ++frame)
        device.render_colors();
    device.ui = nullptr;
    Require(difference(device.render_colors(), wall) == 0.f, "the picture has changed without the PDA");
    device.draws.push_back(screen);
    device.frame.pda_screen = {1.f, 0.f, 1.f, 0.f};
    Require(difference(device.render_colors(), black) == 0.f, "the screen shows an old picture");
    Require(!device.core.fatal_failed(), "the PDA was fatal");
}

// CGammaControl::GenLUT in R4's xr_effgamma.cpp.
float r4_monitor_curve(float color, const OutputCorrection& settings)
{
    const float gamma = 1.f / (settings.gamma + .00001f);
    const float brightness = settings.brightness / 2.f;
    const float contrast = settings.contrast / 2.f;
    return r4::saturate((contrast + .5f) * std::pow(r4::saturate(color), gamma) +
        (brightness - .5f) * .5f - contrast * .5f + .25f);
}

void MonitorSettingsMatchR4()
{
    const r4::Scene scene = DaylightScene();
    int checked = 0;
    for (const VkFormat format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB})
    {
        SurfaceFormatFilter::only = format;
        SurfaceFormatFilter::matched = false;
        ColorDevice device;
        if (!SurfaceFormatFilter::matched)
            continue;
        ++checked;
        device.set_environment(scene);
        device.set_surface(scene);
        // A dark edge and saturated channels, over a part of the scene.
        UiDraw ui = FullscreenUi(device, device.create_solid({1.f, 1.f, 1.f}), 0xff10c0ffu);
        ui.scissor = {0, 0, Window.pixel_extent.width / 2, Window.pixel_extent.height};
        device.ui = &ui;
        for (const char* graph : {GameplayGraph, "r5/rendergraphs/bootstrap.json"})
        {
            device.graph_path = graph;
            device.world = graph == GameplayGraph;
            device.publish_graph();
            for (int frame = 0; frame != 20; ++frame)
                device.render_image();
            const ScreenshotImage plain = device.render_image();
            for (const OutputCorrection& settings : {OutputCorrection{1.5f, 1.f, 1.f},
                     OutputCorrection{1.f, 1.5f, 1.f}, OutputCorrection{1.f, 1.f, .5f},
                     OutputCorrection{.7f, .8f, 1.4f}})
            {
                device.core.set_output_correction(settings);
                ScreenshotImage shown = device.render_image();
                Require(shown.correction == settings, "the picture does not name its correction");
                ScreenshotImage file = shown;
                remove_output_correction(file);
                int changed = 0;
                for (std::size_t index = 0; index != plain.pixels.size(); ++index)
                {
                    if (index % 4 == 3)
                        continue;
                    // The shader reads the color before it is rounded to 8 bits.
                    const float value = plain.pixels[index];
                    const float low = r4_monitor_curve((value - .6f) / 255.f, settings) * 255.f;
                    const float high = r4_monitor_curve((value + .6f) / 255.f, settings) * 255.f;
                    changed += std::abs(shown.pixels[index] - plain.pixels[index]) > 8;
                    Require(shown.pixels[index] >= low - .6f && shown.pixels[index] <= high + .6f,
                        "R4 shows " + std::to_string(low) + " to " + std::to_string(high) +
                        " for " + std::to_string(value) + ", R5 wrote " +
                        std::to_string(shown.pixels[index]));
                    // One step on the screen can be some steps in the file.
                    Require(shown.pixels[index] == 0 || shown.pixels[index] == 255 ||
                            std::abs(file.pixels[index] - plain.pixels[index]) <= 3,
                        "a file kept the correction of the screen");
                }
                Require(changed > 1000, "the correction did not change the picture");
            }
            device.core.set_output_correction({});
            Require(device.render_image().pixels == plain.pixels, "the default settings change the picture");
        }
        Require(!device.core.fatal_failed(), "the correction was fatal");
    }
    SurfaceFormatFilter::only = VK_FORMAT_UNDEFINED;
    Require(checked != 0, "the surface offers none of the formats");
}

// R4 stores UNORM. Whatever the surface offers, the same bytes must arrive.
// The player saves in the menu, so the picture comes from an earlier frame.
void SavePictureShowsTheGameWithoutTheMenu()
{
    const r4::Scene scene = DaylightScene();
    int checked = 0;
    for (const VkFormat format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB})
    {
        SurfaceFormatFilter::only = format;
        SurfaceFormatFilter::matched = false;
        {
            ColorDevice device;
            if (!SurfaceFormatFilter::matched)
                continue;
            ++checked;
            device.set_environment(scene);
            device.set_surface(scene);

            ScreenshotImage picture;
            device.core.read_save_picture();
            device.render_image();
            Require(!device.core.save_picture_reading() && !device.core.take_save_picture(picture, true),
                "a picture was read before any frame of the game was kept");

            device.core.update_save_picture();
            const ScreenshotImage game = device.render_image();

            const UiDraw menu = FullscreenUi(device, device.create_solid({.8f, .6f, .4f}), 0xff4080c0u);
            device.ui = &menu;
            device.world = false;
            device.graph_path = "r5/rendergraphs/bootstrap.json";
            device.publish_graph();
            device.core.read_save_picture();
            const ScreenshotImage shown = device.render_image();
            Require(device.core.save_picture_reading(), "the picture was not read");
            int frames = 0;
            while (!device.core.take_save_picture(picture) && ++frames != 10)
                device.render_image();
            Require(!picture.pixels.empty(), "the picture did not arrive");

            const std::vector<std::byte> file = make_save_picture_file(picture);
            const DdsParseResult parsed = parse_dds(file.data(), file.size());
            Require(parsed && parsed.info.width == 128 && parsed.info.height == 128 &&
                    parsed.info.format == TextureFormat::Bgra8Unorm && parsed.info.mip_levels == 1,
                "the renderer cannot read the picture");
            const std::size_t center = (std::size_t{64} * 128 + 64) * 4;
            const std::size_t source =
                (std::size_t{game.extent.height / 2} * game.extent.width + game.extent.width / 2) * 4;
            const bool bgra = game.format == ScreenshotPixelFormat::Bgra8;
            int menu_difference = 0;
            for (std::size_t channel = 0; channel != 3; ++channel)
            {
                const std::size_t from = source + (bgra ? channel : 2 - channel);
                const int value = std::to_integer<int>(parsed.payload[center + channel]);
                Require(std::abs(value - int(game.pixels[from])) <= 3, "the picture has other colors than the game");
                menu_difference += std::abs(value - int(shown.pixels[from]));
            }
            Require(menu_difference > 30, "the picture shows the menu");
            Require(parsed.payload[center + 3] == std::byte{255}, "the picture is transparent");

            // Quitting right after saving
            device.core.read_save_picture();
            device.render_image();
            Require(device.core.take_save_picture(picture, true) && !picture.pixels.empty(),
                "the picture was lost at the end of the game");

            device.core.forget_save_picture();
            device.core.read_save_picture();
            device.render_image();
            Require(!device.core.save_picture_reading(), "the picture of another game was used");
            Require(!device.core.fatal_failed(), "a picture was fatal");
        }
    }
    SurfaceFormatFilter::only = VK_FORMAT_UNDEFINED;
    Require(checked != 0, "no swapchain format was checked");
}

// The shader of the game swaps red and blue of a vertex color, and the embedded one
// does not. The caller must not notice.
void UiKeepsTheColorOfTheEngineWithBothShaders()
{
    for (const bool game_shaders : {true, false})
    {
        ColorDevice device(DeviceOptions{
            .graph = "r5/rendergraphs/bootstrap.json", .game_shaders = game_shaders});
        device.world = false;
        const r4::Color texel = {.8f, .6f, .4f};
        const UiDraw ui = FullscreenUi(device, device.create_solid(texel), 0xff4080c0u);
        device.ui = &ui;
        device.expect(game_shaders ? "UI with the shaders of the game" : "UI with the embedded shaders",
            Pixel{}, {texel[0] * 64.f / 255.f, texel[1] * 128.f / 255.f, texel[2] * 192.f / 255.f});
        Require(!device.core.fatal_failed(), "a UI draw was fatal");
    }
}

void SwapchainFormatDoesNotChangeColors()
{
    const r4::Scene scene = DaylightScene();
    const Pixel pixel;
    const r4::Color surface = r4::surface(scene, pixel.position(scene.depth));
    int encoding = 0;
    int plain = 0;
    for (const VkFormat format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB,
             VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB})
    {
        const std::string name = "swapchain format " + std::to_string(format);
        SurfaceFormatFilter::only = format;
        SurfaceFormatFilter::matched = false;
        {
            ColorDevice device;
            if (!SurfaceFormatFilter::matched)
            {
                Log.write(name + " is not offered by this surface");
                continue;
            }
            (format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB ?
                encoding : plain) += 1;
            device.set_environment(scene);
            device.set_surface(scene);
            device.expect(name + ", world", pixel, surface);

            // hud_default.ps: texture times vertex color, blended as stored.
            const r4::Color texel = {.8f, .6f, .4f};
            const TextureHandle texture = device.create_solid(texel);
            UiDraw ui = FullscreenUi(device, texture, 0xff4080c0u);
            device.ui = &ui;
            const r4::Color vertex = {64.f / 255.f, 128.f / 255.f, 192.f / 255.f};
            r4::Color color;
            for (std::size_t channel = 0; channel != 3; ++channel)
                color[channel] = texel[channel] * vertex[channel];
            device.expect(name + ", opaque UI", pixel, color);

            ui = FullscreenUi(device, texture, 0x804080c0u);
            r4::Color blended;
            for (std::size_t channel = 0; channel != 3; ++channel)
                blended[channel] = std::lerp(surface[channel], color[channel], 128.f / 255.f);
            device.expect(name + ", translucent UI", pixel, blended);

            // The menu presents through its own graph.
            device.graph_path = "r5/rendergraphs/bootstrap.json";
            device.publish_graph();
            device.world = false;
            ui = FullscreenUi(device, texture, 0xff4080c0u);
            device.expect(name + ", menu UI", pixel, color);
        }
    }
    SurfaceFormatFilter::only = VK_FORMAT_UNDEFINED;
    Require(encoding != 0 && plain != 0, "the surface offers no sRGB and UNORM pair to compare");
}

void RenderOneFrame(Device& device)
{
    const std::array draws = {Device::draw(device.create_mesh().slot,
        device.create_material(device.reserve_texture()).slot)};
    device.render(draws);
}

void ValidationIsOffUnlessRequested()
{
    Device device({.request_validation = false, .require_validation = false});
    Require(!device.core.validation_enabled(), "validation was enabled without a request");
    Require(device.log.count("Vulkan validation") == 0, "validation reported something without a request");
    RenderOneFrame(device);
}

void MissingValidationLayerIsReportedAndNotFatal()
{
    ImageViewFault::hide_layers = true;
    Device device({.require_validation = false});
    ImageViewFault::hide_layers = false;
    Require(!device.core.validation_enabled(), "a missing validation layer was reported as enabled");
    Require(device.log.count("Vulkan validation: Validation was requested but") == 1,
        "the missing validation layer was not reported once");
    RenderOneFrame(device);
}

struct PipelineCacheFile final : R5ShaderCacheStorage
{
    bool read(std::string_view, std::vector<std::byte>& result) override
    {
        result = bytes;
        return !bytes.empty();
    }
    bool replace(std::string_view, const std::vector<std::byte>& source) override
    {
        bytes = source;
        ++writes;
        return true;
    }
    std::vector<std::byte> bytes;
    std::atomic<int> writes = 0;
};

void PipelineCacheSurvivesARestart()
{
    PipelineCacheFile file;
    {
        Device device({.pipeline_cache = &file});
        Require(device.log.count("Vulkan pipeline cache: Loaded 0 bytes") == 1,
            "a missing pipeline cache was not reported as empty");
        RenderOneFrame(device);
        // The write happens on another thread, without a shutdown.
        for (int wait = 0; file.writes == 0 && wait != 500; ++wait)
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        Require(file.writes == 1, "publishing a graph did not save the pipeline cache");
    }
    const std::vector<std::byte> saved = file.bytes;
    const int writes = file.writes;
    {
        Device device({.pipeline_cache = &file});
        Require(device.log.count("Vulkan pipeline cache: Loaded ") == 1 &&
                device.log.count("Vulkan pipeline cache: Loaded 0 bytes") == 0,
            "the saved pipeline cache was not loaded");
        RenderOneFrame(device);
    }
    Require(file.writes == writes, "the second run created pipelines that the cache did not hold");

    file.bytes[file.bytes.size() / 2] ^= std::byte{1};
    {
        Device device({.pipeline_cache = &file});
        Require(device.log.count("Vulkan pipeline cache: Stored cache does not match") == 1,
            "a damaged pipeline cache was not reported");
        RenderOneFrame(device);
    }
    Require(file.bytes.size() == saved.size(), "a damaged pipeline cache was not replaced");
}

struct ShaderCacheEntries final : R5ShaderCacheStorage
{
    bool read(std::string_view identity, std::vector<std::byte>& bytes) override
    {
        const auto entry = entries.find(std::string(identity));
        if (entry == entries.end())
            return false;
        bytes = entry->second;
        return true;
    }
    bool replace(std::string_view identity, const std::vector<std::byte>& bytes) override
    {
        entries[std::string(identity)] = bytes;
        return true;
    }
    std::map<std::string, std::vector<std::byte>> entries;
};

// Every shader of the production graph, with the files that ship.
void GameplayShadersCompileOnlyOnceUntilTheyChange()
{
    struct Files
    {
        static bool read(void* context, std::string_view path, std::vector<std::byte>& bytes)
        {
            auto& files = *static_cast<Files*>(context);
            if (!ReadShaderFile(&files.root, path, bytes))
                return false;
            if (path.ends_with("common/abi_types.hlsl"))
            {
                files.include_read = true;
                if (files.changed)
                    std::ranges::copy(std::as_bytes(std::span(std::string_view(
                        "\n#ifndef XRAY_R5_CHANGED\n"
                        "#define XRAY_R5_CHANGED\nstatic const uint R5_CHANGED = 1u;\n#endif\n"))), std::back_inserter(bytes));
            }
            return true;
        }
        std::filesystem::path root = XRAY_R5_TEST_GAME_SHADERS;
        bool include_read = false;
        bool changed = false;
    } files;
    const R5LoadedRenderGraph& graph = LoadGraph(GameplayGraph);
    ShaderCacheEntries storage;
    R5ShaderCache cache(storage);
    std::size_t changed_stages = 0;
    for (const int pass : {0, 1, 2})
    {
        files.changed = pass == 2;
        R5RenderGraphShaderCompiler compiler(Files::read, &files, &cache);
        compiler.use_half_floats(true);
        std::size_t index = 0;
        for (const R5CompiledRenderGraphNode& compiled : graph.compiled.nodes)
        {
            const R5RenderGraphNode& node = graph.description.nodes[compiled.description_index];
            if (!node.program)
                continue;
            files.include_read = false;
            const R5RenderGraphShaderStatistics before = compiler.statistics();
            R5RenderGraphShaderArtifact artifact;
            std::string diagnostics;
            Require(compiler.compile(node, graph.shader_contracts[index], artifact, diagnostics),
                node.id + " did not compile: " + diagnostics);
            const std::size_t compilations = compiler.statistics().compiled - before.compiled;
            const auto& expected = graph.shader_artifacts[index++].stages;
            if (pass == 0)
                Require(compilations == expected.size(), node.id + " came from an empty cache");
            else if (pass == 1)
                Require(compilations == 0, node.id + " compiled again without a change");
            else
            {
                Require((compilations != 0) == files.include_read,
                    node.id + " did not follow a changed include");
                changed_stages += compilations;
            }
            for (std::size_t stage = 0; pass != 2 && stage != expected.size(); ++stage)
                Require(artifact.stages[stage].spirv == expected[stage].spirv,
                    node.id + " differs from the shader compiled without a cache");
        }
        Log.write("pass " + std::to_string(pass) + ": " +
            std::to_string(compiler.statistics().compiled) + " compiled, " +
            std::to_string(compiler.statistics().cached) + " cached");
    }
    Require(changed_stages != 0, "no shader depends on the include");
}

// The names on the command line, or none to run every test of this part.
std::vector<std::string_view> selected;

// CTest runs the tests in several processes at once. R5_TEST_PART=2/3 selects
// every third test, starting with the second.
unsigned part = 1;
unsigned part_count = 1;

void Run(const char* name, void (*test)())
{
    static unsigned index = 0;
    const bool in_part = index++ % part_count == part - 1;
    if (selected.empty() ? !in_part : std::ranges::find(selected, name) == selected.end())
        return;
    Log.write(std::string("test ") + name);
    test();
}
} // namespace r5_vulkan_device_tests

int R5VulkanDeviceTests(int argument_count, char** arguments)
{
    using namespace r5_vulkan_device_tests;

    Log.open();
    selected.assign(arguments + 1, arguments + argument_count);
    if (const char* value = std::getenv("R5_TEST_PART"))
    {
        Require(std::sscanf(value, "%u/%u", &part, &part_count) == 2 && part != 0 && part <= part_count,
            "R5_TEST_PART is not a part such as 2/3");
    }
    Run("GameplayShadersCompileOnlyOnceUntilTheyChange", GameplayShadersCompileOnlyOnceUntilTheyChange);
    Run("ValidationIsOffUnlessRequested", ValidationIsOffUnlessRequested);
    Run("MissingValidationLayerIsReportedAndNotFatal", MissingValidationLayerIsReportedAndNotFatal);
    Run("PipelineCacheSurvivesARestart", PipelineCacheSurvivesARestart);
    Run("FailedTextureUploadKeepsTheFallback", FailedTextureUploadKeepsTheFallback);
    Run("TexturesThatAreNotThereAreNeverWhite", TexturesThatAreNotThereAreNeverWhite);
    Run("TextureStagingIsReleasedWhenIdle", TextureStagingIsReleasedWhenIdle);
    Run("DeviceLossDuringAnUploadIsFatal", DeviceLossDuringAnUploadIsFatal);
    Run("TexturesCanGoDuringTheirUpload", TexturesCanGoDuringTheirUpload);
    Run("TextureMemoryStaysFlatOverManyLevels", TextureMemoryStaysFlatOverManyLevels);
    Run("TextureResolutionRecoversWithTheMemory", TextureResolutionRecoversWithTheMemory);
    Run("MeshesShareTheIndicesOfAnother", MeshesShareTheIndicesOfAnother);
    Run("ValidationOnlyMeshesUploadNothing", ValidationOnlyMeshesUploadNothing);
    Run("RepeatedLevelLoadsReclaimGeometryMemory", RepeatedLevelLoadsReclaimGeometryMemory);
    Run("IndexBufferGrowsWithItsMeshes", IndexBufferGrowsWithItsMeshes);
    Run("GraphSwitchDuringTextureUploadKeepsRendering", GraphSwitchDuringTextureUploadKeepsRendering);
    Run("UnusableDrawsAreOmittedAndReportedOnce", UnusableDrawsAreOmittedAndReportedOnce);
    Run("EachFrameTellsTheAgeOfItsInput", EachFrameTellsTheAgeOfItsInput);
    Run("AbortedFrameIsPresentedAndRecoverable", AbortedFrameIsPresentedAndRecoverable);
    Run("SceneUploadGrowsWithItsContents", SceneUploadGrowsWithItsContents);
    Run("OrderedDrawsBlendInPlaceInSubmissionOrder", OrderedDrawsBlendInPlaceInSubmissionOrder);
    Run("WaterShadesAndRefractsLikeR4", WaterShadesAndRefractsLikeR4);
    Run("WallmarksMultiplyTheAlbedoLikeR4", WallmarksMultiplyTheAlbedoLikeR4);
    Run("ParticlesBlendOverTheSceneLikeR4", ParticlesBlendOverTheSceneLikeR4);
    Run("EveryFrameStartsItsTransientsWithGarbage", EveryFrameStartsItsTransientsWithGarbage);
    Run("CaptureHasTheImagesOfTheFrame", CaptureHasTheImagesOfTheFrame);
    Run("ResizeStopsFramesUntilTheGraphIsRestaged", ResizeStopsFramesUntilTheGraphIsRestaged);
    Run("LostSurfaceIsMadeAgain", LostSurfaceIsMadeAgain);
    Run("SurfaceThatStaysLostIsFatal", SurfaceThatStaysLostIsFatal);
    Run("LostDeviceIsFatalAtOnce", LostDeviceIsFatalAtOnce);
    Run("LitSurfacesMatchR4", LitSurfacesMatchR4);
    Run("HighlightsMatchR4", HighlightsMatchR4);
    Run("LightmapAndTerrainMatchR4", LightmapAndTerrainMatchR4);
    Run("BumpAndDetailTexturesMatchR4", BumpAndDetailTexturesMatchR4);
    Run("SteepParallaxMatchesR4", SteepParallaxMatchesR4);
    Run("TerrainBumpMatchesR4AtEveryDistance", TerrainBumpMatchesR4AtEveryDistance);
    Run("GBufferKeepsTheSurface", GBufferKeepsTheSurface);
    Run("TerrainLayersWithoutWeightChangeNothing", TerrainLayersWithoutWeightChangeNothing);
    Run("HalfFloatsKeepTheImage", HalfFloatsKeepTheImage);
    Run("SunShaftsMatchR4", SunShaftsMatchR4);
    Run("DepthOfFieldMatchesR4", DepthOfFieldMatchesR4);
    Run("TerrainBumpDoesNotShadowItself", TerrainBumpDoesNotShadowItself);
    Run("CastersBehindTheCameraShadowVisibleGround",
        CastersBehindTheCameraShadowVisibleGround);
    Run("SunShadowsFollowTheQuality", SunShadowsFollowTheQuality);
    Run("TextureFilterFollowsTheSettings", TextureFilterFollowsTheSettings);
    Run("CutoutsUseTheThresholdOfR4", CutoutsUseTheThresholdOfR4);
    Run("GrassMatchesR4", GrassMatchesR4);
    Run("GrassBladesMatchR4", GrassBladesMatchR4);
    Run("UnseenGrassIsLeftOut", UnseenGrassIsLeftOut);
    Run("AnimatedModelsMatchR4", AnimatedModelsMatchR4);
    Run("RainHasTheDropsOfR4", RainHasTheDropsOfR4);
    Run("RainSplashesMatchR4", RainSplashesMatchR4);
    Run("WetSurfacesMatchR4", WetSurfacesMatchR4);
    Run("SpotLightsMatchR4AndDoNotLeak", SpotLightsMatchR4AndDoNotLeak);
    Run("BordersOfLampMapsAreNotRead", BordersOfLampMapsAreNotRead);
    Run("LampsNeedNothingBeyondTheirRange", LampsNeedNothingBeyondTheirRange);
    Run("ShadowsWorkBesideSmaaAndLitObjects", ShadowsWorkBesideSmaaAndLitObjects);
    Run("PointLightsCastShadowsToAllSides", PointLightsCastShadowsToAllSides);
    Run("LightsReachTheHandsLikeR4", LightsReachTheHandsLikeR4);
    Run("LightTilesKeepTheImage", LightTilesKeepTheImage);
    Run("ShadowMapsKeepTheirContents", ShadowMapsKeepTheirContents);
    Run("LevelShadowsStayWhileOthersMove", LevelShadowsStayWhileOthersMove);
    Run("TheSunIgnoresWhatOnlyLampsNeed", TheSunIgnoresWhatOnlyLampsNeed);
    Run("HiddenLampsDrawNoMaps", HiddenLampsDrawNoMaps);
    Run("ShadowViewsMatchTheirPixels", ShadowViewsMatchTheirPixels);
    Run("SurfacesLookTheSameInEveryOrder", SurfacesLookTheSameInEveryOrder);
    Run("SunMapsHoldWhatTheFrameReads", SunMapsHoldWhatTheFrameReads);
    Run("TheSunGoesAndComesBack", TheSunGoesAndComesBack);
    Run("OrderedLeavesCastTheSameShadows", OrderedLeavesCastTheSameShadows);
    Run("OneCopyOfALeafCastsTheSameShadow", OneCopyOfALeafCastsTheSameShadow);
    Run("OneCopyOfALeafLooksTheSame", OneCopyOfALeafLooksTheSame);
    Run("HiddenThingsAreNotMissed", HiddenThingsAreNotMissed);
    Run("WindMovesTreesOutOfHiding", WindMovesTreesOutOfHiding);
    Run("SunMapsMeetWithoutSeams", SunMapsMeetWithoutSeams);
    Run("ShadowsBeginAtTheFootOfThings", ShadowsBeginAtTheFootOfThings);
    Run("SoftSunShadowsHaveNoHoles", SoftSunShadowsHaveNoHoles);
    Run("ShadowMapsOfLostFramesAreDrawnLater", ShadowMapsOfLostFramesAreDrawnLater);
    Run("TransparentSurfacesMatchR4", TransparentSurfacesMatchR4);
    Run("DistortionMovesTheImageLikeR4", DistortionMovesTheImageLikeR4);
    Run("AntialiasingMatchesSmaa", AntialiasingMatchesSmaa);
    Run("TheSceneCanBeSmallerThanTheScreen", TheSceneCanBeSmallerThanTheScreen);
    Run("ScreenEffectsMatchR4", ScreenEffectsMatchR4);
    Run("VisorMatchesR4", VisorMatchesR4);
    Run("PictureSettingsMatchR4", PictureSettingsMatchR4);
    Run("MonitorSettingsMatchR4", MonitorSettingsMatchR4);
    Run("BloomMatchesR4", BloomMatchesR4);
    Run("SkySpritesMatchR4", SkySpritesMatchR4);
    Run("ParticlesClampOverTheToneMappedScene", ParticlesClampOverTheToneMappedScene);
    Run("SkyAndCloudsMatchR4", SkyAndCloudsMatchR4);
    Run("ExposureAdaptsLikeR4", ExposureAdaptsLikeR4);
    Run("ExposureAveragesTheWholeImage", ExposureAveragesTheWholeImage);
    Run("ExposureFollowsTheSkyLikeR4", ExposureFollowsTheSkyLikeR4);
    Run("PdaScreenMatchesR4", PdaScreenMatchesR4);
    Run("DeviceDisplaysMatchR4", DeviceDisplaysMatchR4);
    Run("HandsKeepTheirDepthFarFromTheOrigin", HandsKeepTheirDepthFarFromTheOrigin);
    Run("UiKeepsTheColorOfTheEngineWithBothShaders", UiKeepsTheColorOfTheEngineWithBothShaders);
    Run("SwapchainFormatDoesNotChangeColors", SwapchainFormatDoesNotChangeColors);
    Run("SavePictureShowsTheGameWithoutTheMenu", SavePictureShowsTheGameWithoutTheMenu);
    Log.remove();
    return EXIT_SUCCESS;
}
