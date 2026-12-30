#include "R5VulkanCore.h"
#include "R5PipelineCacheFile.h"
#include "R5RenderGraphExecution.h"
#include "R5RenderGraphVulkanLayout.h"
#include "R5ShaderCache.h"
#include "R5SurfaceContract.h"
#include "R5FrameCapture.h"
#include "../../xrProfiler/FrameHistory.h"
#include "../../xrProfiler/GpuClock.h"
#include "../../xrProfiler/Profiler.h"

#include <volk.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#include <tuple>
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr char ValidationLayer[] = "VK_LAYER_KHRONOS_validation";
constexpr std::uint32_t EnumerationAttempts = 8;
alignas(4) constexpr std::uint32_t BootstrapVertexSpirv[] = {
#include "Shaders/bootstrap_position_color.vert.spv.inc"
};

alignas(4) constexpr std::uint32_t BootstrapFragmentSpirv[] = {
#include "Shaders/bootstrap_position_color.frag.spv.inc"
};

alignas(4) constexpr std::uint32_t BootstrapNoncanonicalSampledOpaqueVertexSpirv[] = {
#include "Shaders/bootstrap_noncanonical_sampled_opaque.vert.spv.inc"
};

alignas(4) constexpr std::uint32_t BootstrapNoncanonicalSampledOpaqueFragmentSpirv[] = {
#include "Shaders/bootstrap_noncanonical_sampled_opaque.frag.spv.inc"
};

alignas(4) constexpr std::uint32_t BootstrapUiVertexSpirv[] = {
#include "Shaders/bootstrap_ui.vert.spv.inc"
};

alignas(4) constexpr std::uint32_t BootstrapUiFragmentSpirv[] = {
#include "Shaders/bootstrap_ui.frag.spv.inc"
};

constexpr VkDeviceSize DynamicUploadChunkSize = 256u * 1024u;
// Limits the number of textures.
constexpr std::uint32_t DescriptorCapacity = 8192;
constexpr VkDeviceSize R4StaticGlobalsSize = 496;
constexpr VkDeviceSize R4ScreenResolutionOffset = 384;
constexpr VkDeviceSize LuminanceGlobalsSize = 176;
constexpr std::uint32_t FrameProfileMaxNodes = 128;
constexpr std::uint32_t FrameProfileQueryCount = FrameProfileMaxNodes * 2;
constexpr std::uint64_t FrameProfileReportInterval = 60;
std::atomic<std::uint64_t> NextResourceOwner = 1;

bool force_validation_layer_environment() noexcept
{
#if defined(_WIN32)
    return _putenv_s("VK_INSTANCE_LAYERS", ValidationLayer) == 0;
#else
    return setenv("VK_INSTANCE_LAYERS", ValidationLayer, 1) == 0;
#endif
}

struct LuminanceGlobalsBlock
{
    float hdr10_parameters[10][4] = {};
    float middle_gray[4] = {};
};
static_assert(sizeof(LuminanceGlobalsBlock) == LuminanceGlobalsSize);

std::uint64_t allocate_resource_owner() noexcept
{
    std::uint64_t owner = NextResourceOwner.fetch_add(1, std::memory_order_relaxed);
    while (owner == 0)
        owner = NextResourceOwner.fetch_add(1, std::memory_order_relaxed);
    return owner;
}

VkFormat texture_format(TextureFormat format) noexcept
{
    switch (format)
    {
    case TextureFormat::Rgba8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
    case TextureFormat::Rgba8Srgb: return VK_FORMAT_R8G8B8A8_SRGB;
    case TextureFormat::Bgra8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
    case TextureFormat::Bgra8Srgb: return VK_FORMAT_B8G8R8A8_SRGB;
    case TextureFormat::A8Unorm: return VK_FORMAT_R8_UNORM;
    case TextureFormat::Bc1Unorm: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case TextureFormat::Bc1Srgb: return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    case TextureFormat::Bc2Unorm: return VK_FORMAT_BC2_UNORM_BLOCK;
    case TextureFormat::Bc2Srgb: return VK_FORMAT_BC2_SRGB_BLOCK;
    case TextureFormat::Bc3Unorm: return VK_FORMAT_BC3_UNORM_BLOCK;
    case TextureFormat::Bc3Srgb: return VK_FORMAT_BC3_SRGB_BLOCK;
    case TextureFormat::Bc4Unorm: return VK_FORMAT_BC4_UNORM_BLOCK;
    case TextureFormat::Bc5Unorm: return VK_FORMAT_BC5_UNORM_BLOCK;
    }
    return VK_FORMAT_UNDEFINED;
}

VkFormat vertex_format(VertexFormat format) noexcept
{
    switch (format)
    {
    case VertexFormat::Float32: return VK_FORMAT_R32_SFLOAT;
    case VertexFormat::Float32x2: return VK_FORMAT_R32G32_SFLOAT;
    case VertexFormat::Float32x3: return VK_FORMAT_R32G32B32_SFLOAT;
    case VertexFormat::Float32x4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case VertexFormat::Uint8x4: return VK_FORMAT_R8G8B8A8_UINT;
    case VertexFormat::Uint8x4Normalized:
    case VertexFormat::Rgba8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
    case VertexFormat::Sint16x2: return VK_FORMAT_R16G16_SINT;
    case VertexFormat::Sint16x4: return VK_FORMAT_R16G16B16A16_SINT;
    case VertexFormat::Sint16x2Normalized: return VK_FORMAT_R16G16_SNORM;
    case VertexFormat::Sint16x4Normalized: return VK_FORMAT_R16G16B16A16_SNORM;
    case VertexFormat::Uint16x2Normalized: return VK_FORMAT_R16G16_UNORM;
    case VertexFormat::Uint16x4Normalized: return VK_FORMAT_R16G16B16A16_UNORM;
    case VertexFormat::Float16x2: return VK_FORMAT_R16G16_SFLOAT;
    case VertexFormat::Float16x4: return VK_FORMAT_R16G16B16A16_SFLOAT;
    }
    return VK_FORMAT_UNDEFINED;
}

bool main_color_format(VkFormat format, MainColorFormat& result) noexcept
{
    switch (format)
    {
    case VK_FORMAT_B8G8R8A8_UNORM: result = MainColorFormat::Bgra8Unorm; return true;
    case VK_FORMAT_B8G8R8A8_SRGB: result = MainColorFormat::Bgra8Srgb; return true;
    case VK_FORMAT_R16G16B16A16_SFLOAT: result = MainColorFormat::Rgba16Float; return true;
    default: return false;
    }
}

bool main_depth_format(VkFormat format, MainDepthFormat& result) noexcept
{
    switch (format)
    {
    case VK_FORMAT_D32_SFLOAT: result = MainDepthFormat::D32Float; return true;
    case VK_FORMAT_D24_UNORM_S8_UINT: result = MainDepthFormat::D24UnormS8Uint; return true;
    case VK_FORMAT_D16_UNORM: result = MainDepthFormat::D16Unorm; return true;
    default: return false;
    }
}

VkPrimitiveTopology vk_topology(UiTopology topology) noexcept
{
    switch (topology)
    {
    case UiTopology::TriangleList: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    case UiTopology::TriangleStrip: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case UiTopology::LineList: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case UiTopology::LineStrip: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    }
    return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

VkDeviceSize align_up_saturated(VkDeviceSize value, VkDeviceSize alignment) noexcept
{
    if (alignment <= 1)
        return value;
    if (value > std::numeric_limits<VkDeviceSize>::max() - (alignment - 1))
        return std::numeric_limits<VkDeviceSize>::max();
    return (value + alignment - 1) & ~(alignment - 1);
}

bool has_name(const char* wanted, const std::vector<VkExtensionProperties>& properties) noexcept
{
    return std::any_of(properties.begin(), properties.end(), [wanted](const VkExtensionProperties& property)
    {
        return wanted && std::strcmp(wanted, property.extensionName) == 0;
    });
}

bool has_name(const char* wanted, const std::vector<VkLayerProperties>& properties) noexcept
{
    return std::any_of(properties.begin(), properties.end(), [wanted](const VkLayerProperties& property)
    {
        return wanted && std::strcmp(wanted, property.layerName) == 0;
    });
}

bool has_name(const char* wanted, const std::vector<const char*>& names) noexcept
{
    return std::any_of(names.begin(), names.end(), [wanted](const char* name)
    {
        return wanted && name && std::strcmp(wanted, name) == 0;
    });
}

template <typename T, typename Query>
VkResult enumerate(Query&& query, std::vector<T>& values)
{
    for (std::uint32_t attempt = 0; attempt < EnumerationAttempts; ++attempt)
    {
        std::uint32_t count = 0;
        VkResult result = query(&count, nullptr);
        if (result != VK_SUCCESS && result != VK_INCOMPLETE)
            return result;

        if (count == 0 && result == VK_SUCCESS)
        {
            values.clear();
            return VK_SUCCESS;
        }

        std::vector<T> next(count);
        std::uint32_t written = count;
        result = query(&written, next.data());
        if (result == VK_SUCCESS)
        {
            next.resize(written);
            values = std::move(next);
            return VK_SUCCESS;
        }
        if (result != VK_INCOMPLETE)
            return result;
    }

    return VK_INCOMPLETE;
}

std::uint32_t device_type_score(VkPhysicalDeviceType type) noexcept
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return 5;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return 4;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return 3;
    case VK_PHYSICAL_DEVICE_TYPE_CPU:
        return 2;
    case VK_PHYSICAL_DEVICE_TYPE_OTHER:
    default:
        return 1;
    }
}

bool less_uuid(const std::array<std::uint8_t, VK_UUID_SIZE>& left,
    const std::array<std::uint8_t, VK_UUID_SIZE>& right) noexcept
{
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end());
}

bool less_name(const std::string& left, const std::string& right) noexcept
{
    return std::lexicographical_compare(left.begin(), left.end(), right.begin(), right.end());
}
} // namespace

namespace detail
{
UiTopologyClass ui_topology_class(UiTopology topology) noexcept
{
    switch (topology)
    {
    case UiTopology::TriangleList:
    case UiTopology::TriangleStrip:
        return UiTopologyClass::Triangle;
    case UiTopology::LineList:
    case UiTopology::LineStrip:
        return UiTopologyClass::Line;
    }
    return UiTopologyClass::Triangle;
}

std::size_t ui_topology_class_index(UiTopology topology) noexcept
{
    if (static_cast<std::uint8_t>(topology) >
        static_cast<std::uint8_t>(UiTopology::LineStrip))
    {
        return std::numeric_limits<std::size_t>::max();
    }
    return static_cast<std::size_t>(ui_topology_class(topology));
}

UiTopology canonical_ui_topology(UiTopologyClass topology_class) noexcept
{
    switch (topology_class)
    {
    case UiTopologyClass::Triangle:
        return UiTopology::TriangleList;
    case UiTopologyClass::Line:
        return UiTopology::LineList;
    }
    return UiTopology::TriangleList;
}

SurfaceMaintenance1Availability surface_maintenance1_availability(
    const SurfaceMaintenance1ExtensionFacts& facts) noexcept
{
    if (!facts.get_surface_capabilities2_khr)
        return {};
    return { facts.surface_maintenance1_khr, facts.surface_maintenance1_ext };
}

SwapchainMaintenance1Flavor choose_swapchain_maintenance1_flavor(const CapabilityFacts& facts) noexcept
{
    if (facts.swapchain_maintenance1_khr_extension && facts.swapchain_maintenance1_khr_feature)
        return SwapchainMaintenance1Flavor::Khr;
    if (facts.swapchain_maintenance1_ext_extension && facts.swapchain_maintenance1_ext_feature)
        return SwapchainMaintenance1Flavor::Ext;
    return SwapchainMaintenance1Flavor::None;
}

CapabilityRejections capability_rejections(const CapabilityFacts& facts) noexcept
{
    CapabilityRejections rejections = 0;
    const auto reject = [&rejections](CapabilityRejection rejection)
    {
        rejections |= static_cast<CapabilityRejections>(rejection);
    };

    if (facts.api_version < VK_API_VERSION_1_3)
        reject(CapabilityRejection::Vulkan13);
    if (!facts.swapchain_extension)
        reject(CapabilityRejection::SwapchainExtension);
    const bool has_maintenance_extension = facts.swapchain_maintenance1_khr_extension ||
        facts.swapchain_maintenance1_ext_extension;
    if (!has_maintenance_extension)
        reject(CapabilityRejection::SwapchainMaintenance1Extension);
    else if (choose_swapchain_maintenance1_flavor(facts) == SwapchainMaintenance1Flavor::None)
        reject(CapabilityRejection::SwapchainMaintenance1Feature);
    if (!facts.graphics_queue)
        reject(CapabilityRejection::GraphicsQueue);
    if (!facts.present_queue)
        reject(CapabilityRejection::PresentQueue);
    if (!facts.surface_formats)
        reject(CapabilityRejection::SurfaceFormats);
    if (!facts.present_modes)
        reject(CapabilityRejection::PresentModes);
    if (!facts.color_attachment)
        reject(CapabilityRejection::ColorAttachment);
    if (!facts.dynamic_rendering)
        reject(CapabilityRejection::DynamicRendering);
    if (!facts.synchronization2)
        reject(CapabilityRejection::Synchronization2);
    if (!facts.descriptor_indexing)
        reject(CapabilityRejection::DescriptorIndexing);
    if (!facts.draw_indirect_count)
        reject(CapabilityRejection::DrawIndirectCount);
    if (!facts.timeline_semaphore)
        reject(CapabilityRejection::TimelineSemaphore);
    if (!facts.buffer_device_address)
        reject(CapabilityRejection::BufferDeviceAddress);
    if (!facts.shader_int64)
        reject(CapabilityRejection::ShaderInt64);
    return rejections;
}

bool capability_supported(const CapabilityFacts& facts) noexcept
{
    return capability_rejections(facts) == 0;
}

CapabilityRank rank_capabilities(const CapabilityFacts& facts) noexcept
{
    CapabilityRank rank;
    rank.supported = capability_supported(facts);
    rank.device_type_score = device_type_score(facts.device_type);
    rank.unified_queue_score = facts.unified_graphics_present_queue ? 1u : 0u;
    rank.api_version = facts.api_version;
    rank.max_image_dimension_2d = facts.max_image_dimension_2d;
    return rank;
}

bool better_capabilities(const CapabilityFacts& candidate, const CapabilityFacts& incumbent) noexcept
{
    const CapabilityRank candidate_rank = rank_capabilities(candidate);
    const CapabilityRank incumbent_rank = rank_capabilities(incumbent);
    if (candidate_rank.supported != incumbent_rank.supported)
        return candidate_rank.supported;
    if (candidate_rank.device_type_score != incumbent_rank.device_type_score)
        return candidate_rank.device_type_score > incumbent_rank.device_type_score;
    if (candidate_rank.unified_queue_score != incumbent_rank.unified_queue_score)
        return candidate_rank.unified_queue_score > incumbent_rank.unified_queue_score;
    if (candidate_rank.api_version != incumbent_rank.api_version)
        return candidate_rank.api_version > incumbent_rank.api_version;
    if (candidate_rank.max_image_dimension_2d != incumbent_rank.max_image_dimension_2d)
        return candidate_rank.max_image_dimension_2d > incumbent_rank.max_image_dimension_2d;
    if (candidate.device_uuid != incumbent.device_uuid)
        return less_uuid(candidate.device_uuid, incumbent.device_uuid);
    return less_name(candidate.device_name, incumbent.device_name);
}

std::size_t select_best_capability(const std::vector<CapabilityFacts>& candidates) noexcept
{
    std::size_t selected = candidates.size();
    for (std::size_t index = 0; index < candidates.size(); ++index)
    {
        if (!capability_supported(candidates[index]))
            continue;
        if (selected == candidates.size() || better_capabilities(candidates[index], candidates[selected]))
            selected = index;
    }
    return selected;
}

float select_base_sampler_anisotropy(
    bool supported, float device_limit, float requested) noexcept
{
    if (!supported)
        return 1.0f;
    const float capped_limit = std::max(1.0f, device_limit);
    return std::min(std::max(1.0f, requested), capped_limit);
}

bool surface_suspended(const FrameWindowState& state) noexcept
{
  return state.minimized || state.pixel_extent.width == 0 ||
         state.pixel_extent.height == 0;
}

VkExtent2D choose_extent(const VkSurfaceCapabilitiesKHR& capabilities, PixelExtent pixels) noexcept
{
    if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max())
        return capabilities.currentExtent;

    return {
        .width = std::clamp(pixels.width, capabilities.minImageExtent.width,
                            capabilities.maxImageExtent.width),
        .height = std::clamp(pixels.height, capabilities.minImageExtent.height,
                             capabilities.maxImageExtent.height),
    };
}

VkSurfaceFormatKHR choose_surface_format(const std::vector<VkSurfaceFormatKHR>& formats) noexcept
{
    if (formats.empty())
      return {.format = VK_FORMAT_UNDEFINED,
              .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};

    VkSurfaceFormatKHR selected = formats.front();
    if (formats.size() == 1 && selected.format == VK_FORMAT_UNDEFINED)
        selected.format = VK_FORMAT_B8G8R8A8_UNORM;

    // Frames are display-encoded like R4's, so UNORM stores them unchanged. The
    // present shaders cancel the encoding of an sRGB format.
    constexpr std::array preferred = {
        VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_B8G8R8A8_SRGB, VK_FORMAT_R8G8B8A8_SRGB,
    };
    for (const VkFormat candidate : preferred)
    {
        for (const VkSurfaceFormatKHR& format : formats)
        {
            if (format.format == candidate &&
                format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                return format;
            }
        }
    }
    return selected;
}

VkPresentModeKHR choose_present_mode(
    const std::vector<VkPresentModeKHR>& modes, bool vsync) noexcept
{
    if (!vsync)
    {
        // Mailbox does not wait either, and does not tear.
        for (const VkPresentModeKHR mode : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR})
        {
            if (std::find(modes.begin(), modes.end(), mode) != modes.end())
                return mode;
        }
    }
    const auto fifo = std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_FIFO_KHR);
    return fifo != modes.end() ? *fifo : (modes.empty() ? VK_PRESENT_MODE_FIFO_KHR : modes.front());
}

std::uint32_t choose_image_count(const VkSurfaceCapabilitiesKHR& capabilities) noexcept
{
    std::uint32_t image_count = capabilities.minImageCount + 1;
    if (image_count < capabilities.minImageCount)
        image_count = capabilities.minImageCount;
    if (capabilities.maxImageCount > 0)
        image_count = std::min(image_count, capabilities.maxImageCount);
    return image_count;
}

VkCompositeAlphaFlagBitsKHR choose_composite_alpha(const VkSurfaceCapabilitiesKHR& capabilities) noexcept
{
    constexpr std::array<VkCompositeAlphaFlagBitsKHR, 4> modes = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
    };
    for (VkCompositeAlphaFlagBitsKHR mode : modes)
    {
        if (capabilities.supportedCompositeAlpha & mode)
            return mode;
    }
    return VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
}

ResultClass classify_acquire_result(VkResult result) noexcept
{
    if (result == VK_SUCCESS)
        return ResultClass::Success;
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR ||
        result == VK_ERROR_SURFACE_LOST_KHR)
        return ResultClass::Recoverable;
    return ResultClass::Fatal;
}

ResultClass classify_present_result(VkResult result) noexcept
{
    if (result == VK_SUCCESS)
        return ResultClass::Success;
    if (result == VK_SUBOPTIMAL_KHR || result == VK_ERROR_OUT_OF_DATE_KHR ||
        result == VK_ERROR_SURFACE_LOST_KHR)
        return ResultClass::Recoverable;
    return ResultClass::Fatal;
}

std::uint64_t elapsed_timestamp(std::uint64_t begin, std::uint64_t end, std::uint32_t valid_bits) noexcept
{
    const std::uint64_t mask = valid_bits >= 64 ? ~0ULL : (1ULL << valid_bits) - 1ULL;
    return (end - begin) & mask;
}

std::uint64_t own_timestamp(std::uint64_t begin, std::uint64_t end, std::uint64_t previous_end,
    std::uint32_t valid_bits) noexcept
{
    return std::min(elapsed_timestamp(begin, end, valid_bits),
        elapsed_timestamp(previous_end, end, valid_bits));
}

bool present_result_enqueued(VkResult result) noexcept
{
    return result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR;
}
} // namespace detail

void remove_output_correction(ScreenshotImage& image)
{
    if (image.correction == OutputCorrection{})
        return;
    // Inverts r5_output_correction() of common/present.hlsl.
    const float contrast = image.correction.contrast * .5f;
    const float brightness = image.correction.brightness * .5f;
    const float offset = (brightness - .5f) * .5f - contrast * .5f + .25f;
    std::array<std::uint8_t, 256> original = {};
    for (std::size_t value = 0; value != original.size(); ++value)
    {
        const float base = std::clamp((value / 255.f - offset) / (contrast + .5f), 0.f, 1.f);
        original[value] = static_cast<std::uint8_t>(
            std::lround(std::pow(base, image.correction.gamma + .00001f) * 255.f));
    }
    for (std::size_t pixel = 0; pixel + 4 <= image.pixels.size(); pixel += 4)
    {
        for (std::size_t channel = 0; channel != 3; ++channel)
            image.pixels[pixel + channel] = original[image.pixels[pixel + channel]];
    }
    image.correction = {};
}

const char* frame_profile_stage_name(FrameProfileStage stage) noexcept
{
    static constexpr std::array<const char*,
        static_cast<std::size_t>(FrameProfileStage::Count)> StageNames = {
        "frame_fence_wait", "acquire_image", "present_fence_wait",
        "image_fence_wait", "command_buffer_begin", "scene_publish",
        "scene_upload", "scene_scan", "scene_cache_build",
        "scene_buffer_prepare", "scene_buffer_copy", "scene_descriptors",
        "graph_setup", "graph_record", "command_buffer_end", "queue_submit",
        "queue_present"};
    const std::size_t index = static_cast<std::size_t>(stage);
    return index < StageNames.size() ? StageNames[index] : "unknown";
}

void detail::update_frame_statistics_metric(
    FrameStatisticsMetric& metric, double milliseconds) noexcept
{
    metric.milliseconds = milliseconds;
    ++metric.samples;
    metric.available = true;
}

VulkanCore::VulkanCore(VulkanSurfaceProvider& surface_provider,
    DiagnosticCallback diagnostic_callback, void* diagnostic_user,
    R5ShaderProgramProvider* shader_program_provider,
    bool request_validation, R5ShaderCacheStorage* pipeline_cache_storage) noexcept
    : surface_provider_(surface_provider), shader_program_provider_(shader_program_provider),
      pipeline_cache_storage_(pipeline_cache_storage),
      diagnostic_callback_(diagnostic_callback), diagnostic_user_(diagnostic_user),
      validation_requested_(request_validation),
      resource_owner_(allocate_resource_owner())
{
}

VulkanCore::~VulkanCore()
{
    shutdown();
}

VKAPI_ATTR VkBool32 VKAPI_CALL VulkanCore::debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) noexcept
{
    auto* self = static_cast<VulkanCore*>(user);
    if (!self)
        return VK_FALSE;

    DiagnosticSeverity diagnostic_severity = DiagnosticSeverity::Info;
    VkResult result = VK_SUCCESS;
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
    {
        diagnostic_severity = DiagnosticSeverity::Error;
        result = VK_ERROR_VALIDATION_FAILED_EXT;
        self->validation_failed_.store(true, std::memory_order_relaxed);
    }
    else if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
    {
        diagnostic_severity = DiagnosticSeverity::Warning;
    }

    self->emit(diagnostic_severity, "Vulkan validation", result, "%s",
        data && data->pMessage ? data->pMessage : "(no message)");
    return VK_FALSE;
}

void VulkanCore::emit(DiagnosticSeverity severity, const char* operation,
    VkResult result, const char* format, ...) const noexcept
{
    if (!diagnostic_callback_)
        return;

    char message[1024] = {};
    if (format)
    {
        va_list arguments;
        va_start(arguments, format);
        std::vsnprintf(message, sizeof(message), format, arguments);
        va_end(arguments);
    }

    const Diagnostic diagnostic = {.severity = severity,
                                   .operation =
                                       operation ? operation : "R5 Vulkan",
                                   .message = message,
                                   .result = result};
    diagnostic_callback_(diagnostic, diagnostic_user_);
}

Status VulkanCore::fail(const char* operation, VkResult result, const char* message) noexcept
{
    if (!fatal_)
        failure_ = result;
    fatal_ = true;
    frame_acquired_ = false;
    recreate_after_present_ = false;
    emit(DiagnosticSeverity::Error, operation, result, "%s", message ? message : "operation failed");
    return Status::Fatal;
}

bool VulkanCore::check(VkResult result, const char* operation) noexcept
{
    if (result == VK_SUCCESS)
        return true;

    char message[96] = {};
    std::snprintf(message, sizeof(message), "Vulkan operation failed (%d)", static_cast<int>(result));
    fail(operation, result, message);
    return false;
}

bool VulkanCore::check_upload(VkResult result, const char* operation) noexcept
{
    if (result == VK_SUCCESS)
        return true;
    if (result == VK_ERROR_DEVICE_LOST)
        upload_device_lost_.store(true, std::memory_order_release);
    emit(DiagnosticSeverity::Error, operation, result,
        "R5 texture upload failed; affected textures keep their fallback");
    return false;
}

VkResult VulkanCore::wait_device_idle() noexcept
{
    // Waiting for the device needs exclusive access to every queue, and the
    // upload worker submits on its own schedule.
    std::lock_guard queue_lock(graphics_queue_mutex_);
    return vkDeviceWaitIdle(device_);
}

bool VulkanCore::create_shader_module(std::string_view shader_name,
    R5ShaderStage stage, const std::uint32_t* embedded_spirv,
    std::size_t embedded_size, const char* operation,
    VkShaderModule& shader_module,
    std::string_view recipe_identity) noexcept
{
    shader_module = VK_NULL_HANDLE;
    R5ShaderProgramArtifact runtime_program;
    std::string diagnostics;
    const void* code = embedded_spirv;
    std::size_t code_size = embedded_size;
    if (shader_program_provider_)
    {
        R5ShaderProgramKey program;
        program.source_identity = shader_name;
        program.stage = stage;
        program.target_profile = r5_shader_stage_profile(stage);
        program.defines = r5_default_r4_shader_defines();
        program.recipe_identity = recipe_identity;
        if (!shader_program_provider_->load_program(
                program, runtime_program, diagnostics))
        {
            emit(DiagnosticSeverity::Error, operation,
                VK_ERROR_INITIALIZATION_FAILED, "%s",
                diagnostics.empty() ? "Runtime shader compilation failed" :
                                      diagnostics.c_str());
            return false;
        }
        code = runtime_program.spirv.data();
        code_size = runtime_program.spirv.size();
    }
    else
    {
        R5SpirvMetadata metadata;
        if (!reflect_r5_spirv(
                std::span{ embedded_spirv,
                    embedded_size / sizeof(std::uint32_t) },
                metadata, diagnostics) ||
            metadata.stage != stage || metadata.entry_point != "main")
        {
            emit(DiagnosticSeverity::Error, operation,
                VK_ERROR_INVALID_SHADER_NV, "%s",
                diagnostics.empty() ?
                    "Embedded SPIR-V entry point does not match its R5 stage" :
                    diagnostics.c_str());
            return false;
        }
    }

    VkShaderModuleCreateInfo create_info = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = code_size,
        .pCode = static_cast<const std::uint32_t*>(code),
    };
    return check(vkCreateShaderModule(
                     device_, &create_info, nullptr, &shader_module),
        operation);
}

bool VulkanCore::create_instance()
{
    std::uint32_t loader_version = VK_API_VERSION_1_0;
    const auto enumerate_version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    if (enumerate_version && !check(enumerate_version(&loader_version), "vkEnumerateInstanceVersion"))
        return false;
    if (loader_version < VK_API_VERSION_1_3)
    {
        emit(DiagnosticSeverity::Error, "XRAY_R5_V1", VK_ERROR_INCOMPATIBLE_DRIVER,
            "Vulkan 1.3 is required; loader reports %u.%u",
            VK_VERSION_MAJOR(loader_version), VK_VERSION_MINOR(loader_version));
        fatal_ = true;
        return false;
    }

    std::vector<const char*> extensions;
    if (!surface_provider_.required_instance_extensions(extensions))
    {
        fail("required_instance_extensions", VK_ERROR_EXTENSION_NOT_PRESENT, surface_provider_.error_string());
        return false;
    }

    std::vector<VkExtensionProperties> extension_properties;
    VkResult result = enumerate<VkExtensionProperties>(
        [](std::uint32_t* count, VkExtensionProperties* properties)
        {
            return vkEnumerateInstanceExtensionProperties(nullptr, count, properties);
        }, extension_properties);
    if (!check(result, "vkEnumerateInstanceExtensionProperties"))
        return false;

    const detail::SurfaceMaintenance1ExtensionFacts maintenance_extensions = {
        .get_surface_capabilities2_khr =
            has_name(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME,
                     extension_properties),
        .surface_maintenance1_khr = has_name(
            VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME, extension_properties),
        .surface_maintenance1_ext = has_name(
            VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME, extension_properties),
    };
    const detail::SurfaceMaintenance1Availability surface_maintenance =
        detail::surface_maintenance1_availability(maintenance_extensions);
    if (!surface_maintenance.khr && !surface_maintenance.ext)
    {
        fail("XRAY_R5_V1", VK_ERROR_EXTENSION_NOT_PRESENT,
            "No complete surface-maintenance chain is available: require VK_KHR_get_surface_capabilities2 "
            "with VK_KHR_surface_maintenance1 or VK_EXT_surface_maintenance1");
        return false;
    }

    khr_surface_maintenance1_enabled_ = surface_maintenance.khr;
    ext_surface_maintenance1_enabled_ = surface_maintenance.ext;
    extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
    if (khr_surface_maintenance1_enabled_)
        extensions.push_back(VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    if (ext_surface_maintenance1_enabled_)
        extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);

    std::vector<const char*> unique_extensions;
    unique_extensions.reserve(extensions.size() + 1);
    for (const char* extension : extensions)
    {
        const bool unavailable_surface_maintenance = extension &&
            ((std::strcmp(extension, VK_KHR_SURFACE_MAINTENANCE_1_EXTENSION_NAME) == 0 &&
                 !khr_surface_maintenance1_enabled_) ||
                (std::strcmp(extension, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME) == 0 &&
                    !ext_surface_maintenance1_enabled_));
        if (unavailable_surface_maintenance)
            continue;
        if (!extension || !has_name(extension, extension_properties))
        {
            emit(DiagnosticSeverity::Error, "XRAY_R5_V1", VK_ERROR_EXTENSION_NOT_PRESENT,
                "Required Vulkan instance extension is unavailable: %s", extension ? extension : "(null)");
            fatal_ = true;
            return false;
        }
        if (!has_name(extension, unique_extensions))
            unique_extensions.push_back(extension);
    }
    extensions = std::move(unique_extensions);

    std::vector<VkLayerProperties> layer_properties;
    result = enumerate<VkLayerProperties>(
        [](std::uint32_t* count, VkLayerProperties* properties)
        {
            return vkEnumerateInstanceLayerProperties(count, properties);
        }, layer_properties);
    if (!check(result, "vkEnumerateInstanceLayerProperties"))
        return false;

    const bool has_validation = has_name(ValidationLayer, layer_properties);
    const bool has_debug_utils = has_name(VK_EXT_DEBUG_UTILS_EXTENSION_NAME, extension_properties);
#if defined(_WIN32)
    // Wine hides the layers of the host loader; VK_INSTANCE_LAYERS still reaches them.
    constexpr bool hidden_layer_allowed = true;
#else
    constexpr bool hidden_layer_allowed = false;
#endif
    std::vector<const char*> layers;
    validation_enabled_ = validation_requested_ && has_debug_utils &&
        (has_validation || hidden_layer_allowed);
    if (validation_enabled_)
    {
        if (has_validation)
            layers.push_back(ValidationLayer);
        if (!has_name(VK_EXT_DEBUG_UTILS_EXTENSION_NAME, extensions))
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        emit(DiagnosticSeverity::Info, "Vulkan validation", VK_SUCCESS,
            has_validation ?
                "Khronos validation and debug utils enabled" :
                "Khronos validation forced through VK_INSTANCE_LAYERS; frontend layer enumeration is hidden");
    }
    else if (validation_requested_)
    {
        emit(DiagnosticSeverity::Warning, "Vulkan validation",
            has_debug_utils ? VK_ERROR_LAYER_NOT_PRESENT : VK_ERROR_EXTENSION_NOT_PRESENT,
            "Validation was requested but %s is not installed; continuing without validation",
            has_debug_utils ? ValidationLayer : VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    const VkApplicationInfo application = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pNext = nullptr,
        .pApplicationName = "XRayR5VulkanCore",
        .applicationVersion = 1,
        .pEngineName = "Xray-Monolith",
        .engineVersion = 1,
        .apiVersion = VK_API_VERSION_1_3,
    };

    VkDebugUtilsMessengerCreateInfoEXT debug_info = {
        .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    if (validation_enabled_)
    {
        debug_info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debug_info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        debug_info.pfnUserCallback = debug_callback;
        debug_info.pUserData = this;
    }

    VkInstanceCreateInfo create_info = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext = validation_enabled_ ? &debug_info : nullptr,
        .pApplicationInfo = &application,
        .enabledLayerCount = static_cast<std::uint32_t>(layers.size()),
        .ppEnabledLayerNames = layers.data(),
        .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    };
    if (!check(vkCreateInstance(&create_info, nullptr, &instance_), "vkCreateInstance"))
        return false;
    volkLoadInstance(instance_);

    if (validation_enabled_)
    {
        const auto create_debug = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
        if (!create_debug)
        {
            fail("vkCreateDebugUtilsMessengerEXT", VK_ERROR_EXTENSION_NOT_PRESENT,
                "VK_EXT_debug_utils was enabled but its create function is unavailable");
            return false;
        }
        if (!check(create_debug(instance_, &debug_info, nullptr, &debug_messenger_),
                "vkCreateDebugUtilsMessengerEXT"))
            return false;
    }
    return !validation_failed_.load(std::memory_order_relaxed);
}

void VulkanCore::create_pipeline_cache()
{
    std::vector<std::byte> file;
    std::span<const std::byte> data;
    if (pipeline_cache_storage_ && pipeline_cache_storage_->read(
            pipeline_cache_file_identity(physical_device_properties_), file))
    {
        data = decode_pipeline_cache_file(physical_device_properties_, file);
        if (data.empty())
            emit(DiagnosticSeverity::Info, "Vulkan pipeline cache", VK_SUCCESS,
                "Stored cache does not match this driver or is damaged; starting empty");
    }
    VkPipelineCacheCreateInfo create_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
        .initialDataSize = data.size(),
        .pInitialData = data.data()};
    VkResult result = vkCreatePipelineCache(device_, &create_info, nullptr, &pipeline_cache_);
    if (result != VK_SUCCESS && !data.empty())
    {
        data = {};
        create_info.initialDataSize = 0;
        create_info.pInitialData = nullptr;
        result = vkCreatePipelineCache(device_, &create_info, nullptr, &pipeline_cache_);
    }
    if (result != VK_SUCCESS)
    {
        // Pipelines can be created without a cache.
        pipeline_cache_ = VK_NULL_HANDLE;
        emit(DiagnosticSeverity::Warning, "Vulkan pipeline cache", result,
            "vkCreatePipelineCache failed; pipelines are not cached");
        return;
    }
    saved_pipeline_cache_size_ = data.size();
    emit(DiagnosticSeverity::Info, "Vulkan pipeline cache", VK_SUCCESS,
        "Loaded %zu bytes", data.size());
}

void VulkanCore::save_pipeline_cache() noexcept
{
    if (!pipeline_cache_storage_ || pipeline_cache_ == VK_NULL_HANDLE)
        return;
    try
    {
        std::size_t size = 0;
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, nullptr) != VK_SUCCESS ||
            size == saved_pipeline_cache_size_)
        {
            return;
        }
        std::vector<std::byte> data(size);
        if (vkGetPipelineCacheData(device_, pipeline_cache_, &size, data.data()) != VK_SUCCESS)
            return;
        data.resize(size);
        const std::vector<std::byte> file =
            encode_pipeline_cache_file(physical_device_properties_, data);
        // A failed write is not repeated until the cache grows again.
        saved_pipeline_cache_size_ = size;
        if (pipeline_cache_storage_->replace(
                pipeline_cache_file_identity(physical_device_properties_), file))
        {
            emit(DiagnosticSeverity::Info, "Vulkan pipeline cache", VK_SUCCESS,
                "Saved %zu bytes", size);
        }
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Warning, "Vulkan pipeline cache",
            VK_ERROR_OUT_OF_HOST_MEMORY, "The cache was not saved");
    }
}

void VulkanCore::start_pipeline_cache_save() noexcept
{
    // Shutdown saves whatever a running save misses.
    if (pipeline_cache_save_.valid() &&
        pipeline_cache_save_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return;
    }
    try
    {
        pipeline_cache_save_ = std::async(std::launch::async,
            [this] { save_pipeline_cache(); });
    }
    catch (...)
    {
        // No thread is available. Shutdown saves the cache.
    }
}

bool VulkanCore::select_physical_device()
{
    struct Candidate
    {
        VkPhysicalDevice device = VK_NULL_HANDLE;
        detail::CapabilityFacts facts;
        std::uint32_t graphics_family = 0;
        std::uint32_t present_family = 0;
        bool memory_budget = false;
        bool calibrated_timestamps = false;
        bool drm_numbers = false;
    };

    std::vector<VkPhysicalDevice> devices;
    VkResult result = enumerate<VkPhysicalDevice>(
        [this](std::uint32_t* count, VkPhysicalDevice* values)
        {
            return vkEnumeratePhysicalDevices(instance_, count, values);
        }, devices);
    if (!check(result, "vkEnumeratePhysicalDevices"))
        return false;

    std::vector<Candidate> candidates;
    std::vector<detail::CapabilityFacts> facts;
    candidates.reserve(devices.size());
    facts.reserve(devices.size());

    for (VkPhysicalDevice device : devices)
    {
        Candidate candidate;
        candidate.device = device;

        VkPhysicalDeviceIDProperties id_properties = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceProperties2 properties = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = &id_properties,
        };
        vkGetPhysicalDeviceProperties2(device, &properties);
        candidate.facts.api_version = properties.properties.apiVersion;
        candidate.facts.device_type = properties.properties.deviceType;
        candidate.facts.max_image_dimension_2d = properties.properties.limits.maxImageDimension2D;
        std::copy_n(id_properties.deviceUUID, VK_UUID_SIZE, candidate.facts.device_uuid.begin());
        candidate.facts.device_name = properties.properties.deviceName;

        VkPhysicalDeviceVulkan12Features vulkan12_features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        };
        VkPhysicalDeviceVulkan13Features vulkan13_features = {
            .sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        };
        vulkan12_features.pNext = &vulkan13_features;
        VkPhysicalDeviceFeatures2 device_features = {
            .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
            .pNext = &vulkan12_features,
        };
        vkGetPhysicalDeviceFeatures2(device, &device_features);
        candidate.facts.dynamic_rendering =
            vulkan13_features.dynamicRendering == VK_TRUE;
        candidate.facts.synchronization2 =
            vulkan13_features.synchronization2 == VK_TRUE;
        candidate.facts.descriptor_indexing =
            vulkan12_features.descriptorIndexing == VK_TRUE &&
            vulkan12_features.runtimeDescriptorArray == VK_TRUE &&
            vulkan12_features.descriptorBindingPartiallyBound == VK_TRUE &&
            vulkan12_features.descriptorBindingUpdateUnusedWhilePending == VK_TRUE &&
            vulkan12_features.descriptorBindingUniformBufferUpdateAfterBind == VK_TRUE &&
            vulkan12_features.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE &&
            vulkan12_features.descriptorBindingStorageImageUpdateAfterBind == VK_TRUE &&
            vulkan12_features.descriptorBindingStorageBufferUpdateAfterBind == VK_TRUE &&
            vulkan12_features.shaderUniformBufferArrayNonUniformIndexing == VK_TRUE &&
            vulkan12_features.shaderSampledImageArrayNonUniformIndexing == VK_TRUE &&
            vulkan12_features.shaderStorageImageArrayNonUniformIndexing == VK_TRUE &&
            vulkan12_features.shaderStorageBufferArrayNonUniformIndexing == VK_TRUE;
        candidate.facts.draw_indirect_count =
            vulkan12_features.drawIndirectCount == VK_TRUE;
        candidate.facts.timeline_semaphore =
            vulkan12_features.timelineSemaphore == VK_TRUE;
        candidate.facts.buffer_device_address =
            vulkan12_features.bufferDeviceAddress == VK_TRUE;
        candidate.facts.shader_int64 =
            device_features.features.shaderInt64 == VK_TRUE;

        std::vector<VkExtensionProperties> extensions;
        result = enumerate<VkExtensionProperties>(
            [device](std::uint32_t* count, VkExtensionProperties* values)
            {
                return vkEnumerateDeviceExtensionProperties(device, nullptr, count, values);
            }, extensions);
        if (!check(result, "vkEnumerateDeviceExtensionProperties"))
            return false;
        candidate.facts.swapchain_extension = has_name(VK_KHR_SWAPCHAIN_EXTENSION_NAME, extensions);
        candidate.memory_budget =
            has_name(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME, extensions);
        candidate.calibrated_timestamps =
            has_name(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME, extensions);
        candidate.drm_numbers = has_name(VK_EXT_PHYSICAL_DEVICE_DRM_EXTENSION_NAME, extensions);
        candidate.facts.swapchain_maintenance1_khr_extension = khr_surface_maintenance1_enabled_ &&
            has_name(VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME, extensions);
        candidate.facts.swapchain_maintenance1_ext_extension = ext_surface_maintenance1_enabled_ &&
            has_name(VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME, extensions);

        const auto query_maintenance_feature =
            [device](VkStructureType structure_type) noexcept {
              VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR
                  maintenance_features = {.sType = structure_type};
              VkPhysicalDeviceFeatures2 features = {
                  .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                  .pNext = &maintenance_features,
              };
              vkGetPhysicalDeviceFeatures2(device, &features);
              return maintenance_features.swapchainMaintenance1 == VK_TRUE;
            };
        if (candidate.facts.swapchain_maintenance1_khr_extension)
        {
          candidate.facts
              .swapchain_maintenance1_khr_feature = query_maintenance_feature(
              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR);
        }
        if (candidate.facts.swapchain_maintenance1_ext_extension)
        {
          candidate.facts
              .swapchain_maintenance1_ext_feature = query_maintenance_feature(
              VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT);
        }

        std::uint32_t family_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, nullptr);
        std::vector<VkQueueFamilyProperties> families(family_count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &family_count, families.data());
        families.resize(family_count);

        const std::uint32_t invalid_family = std::numeric_limits<std::uint32_t>::max();
        std::uint32_t first_graphics = invalid_family;
        std::uint32_t first_present = invalid_family;
        std::uint32_t unified = invalid_family;
        for (std::uint32_t index = 0; index < family_count; ++index)
        {
            VkBool32 supports_present = VK_FALSE;
            if (!check(vkGetPhysicalDeviceSurfaceSupportKHR(device, index, surface_, &supports_present),
                    "vkGetPhysicalDeviceSurfaceSupportKHR"))
                return false;

            const bool supports_graphics = (families[index].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
            if (supports_graphics && first_graphics == invalid_family)
                first_graphics = index;
            if (supports_present && first_present == invalid_family)
                first_present = index;
            if (supports_graphics && supports_present && unified == invalid_family)
                unified = index;
        }

        candidate.facts.graphics_queue = first_graphics != invalid_family;
        candidate.facts.present_queue = first_present != invalid_family;
        candidate.facts.unified_graphics_present_queue = unified != invalid_family;
        if (unified != invalid_family)
        {
            candidate.graphics_family = unified;
            candidate.present_family = unified;
        }
        else
        {
            candidate.graphics_family = first_graphics;
            candidate.present_family = first_present;
        }

        VkSurfaceCapabilitiesKHR capabilities = {};
        if (!check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(device, surface_, &capabilities),
                "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
            return false;
        candidate.facts.color_attachment =
            (capabilities.supportedUsageFlags &
             VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) != 0;

        std::vector<VkSurfaceFormatKHR> formats;
        result = enumerate<VkSurfaceFormatKHR>(
            [this, device](std::uint32_t* count, VkSurfaceFormatKHR* values)
            {
                return vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface_, count, values);
            }, formats);
        if (!check(result, "vkGetPhysicalDeviceSurfaceFormatsKHR"))
            return false;
        candidate.facts.surface_formats = !formats.empty();

        std::vector<VkPresentModeKHR> modes;
        result = enumerate<VkPresentModeKHR>(
            [this, device](std::uint32_t* count, VkPresentModeKHR* values)
            {
                return vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface_, count, values);
            }, modes);
        if (!check(result, "vkGetPhysicalDeviceSurfacePresentModesKHR"))
            return false;
        candidate.facts.present_modes = !modes.empty();

        const detail::CapabilityRejections rejections = detail::capability_rejections(candidate.facts);
        if (rejections != 0)
        {
            emit(DiagnosticSeverity::Warning, "XRAY_R5_V1", VK_ERROR_FEATURE_NOT_PRESENT,
                "Rejected GPU %s (capability mask 0x%08x)", candidate.facts.device_name.c_str(),
                static_cast<unsigned>(rejections));
        }
        facts.push_back(candidate.facts);
        candidates.push_back(std::move(candidate));
    }

    const std::size_t selected = detail::select_best_capability(facts);
    if (selected == facts.size())
    {
        fail("XRAY_R5_V1", VK_ERROR_FEATURE_NOT_PRESENT,
            "No Vulkan 1.3 device satisfies R5 swapchain, surface, dynamic-rendering, synchronization2, descriptor-indexing, draw-indirect-count, timeline-semaphore, buffer-device-address, and shaderInt64 requirements");
        return false;
    }

    physical_device_ = candidates[selected].device;
    vkGetPhysicalDeviceProperties(physical_device_, &physical_device_properties_);
    graphics_family_ = candidates[selected].graphics_family;
    present_family_ = candidates[selected].present_family;
    swapchain_maintenance1_flavor_ =
        detail::choose_swapchain_maintenance1_flavor(candidates[selected].facts);
    memory_budget_enabled_ = candidates[selected].memory_budget;
    calibrated_timestamps_enabled_ = candidates[selected].calibrated_timestamps;
    if (candidates[selected].drm_numbers)
        sample_gpu_clock();
    const detail::CapabilityFacts& selected_facts = candidates[selected].facts;
    emit(DiagnosticSeverity::Info, "XRAY_R5_V1", VK_SUCCESS,
        "Selected GPU %s, Vulkan %u.%u, graphics queue %u, present queue %u; required features supported: descriptorIndexing, drawIndirectCount, timelineSemaphore, bufferDeviceAddress, shaderInt64",
        selected_facts.device_name.c_str(), VK_VERSION_MAJOR(selected_facts.api_version),
        VK_VERSION_MINOR(selected_facts.api_version), graphics_family_, present_family_);
    return true;
}

bool VulkanCore::create_device()
{
    constexpr float priority = 1.0f;
    std::array<VkDeviceQueueCreateInfo, 2> queue_infos = {};
    std::uint32_t queue_count = 0;

    queue_infos[queue_count] = {.sType =
                                    VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue_infos[queue_count].queueFamilyIndex = graphics_family_;
    queue_infos[queue_count].queueCount = 1;
    queue_infos[queue_count].pQueuePriorities = &priority;
    ++queue_count;
    if (present_family_ != graphics_family_)
    {
      queue_infos[queue_count] = {
          .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
      queue_infos[queue_count].queueFamilyIndex = present_family_;
      queue_infos[queue_count].queueCount = 1;
      queue_infos[queue_count].pQueuePriorities = &priority;
      ++queue_count;
    }

    const char* maintenance_extension = swapchain_maintenance1_flavor_ ==
            detail::SwapchainMaintenance1Flavor::Khr ?
        VK_KHR_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME : VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME;
    std::vector<const char*> extensions = {
        VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        maintenance_extension,
    };
    if (memory_budget_enabled_)
        extensions.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    if (calibrated_timestamps_enabled_)
        extensions.push_back(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
    VkPhysicalDeviceSwapchainMaintenance1FeaturesKHR maintenance_features = {
        .sType =
            swapchain_maintenance1_flavor_ ==
                    detail::SwapchainMaintenance1Flavor::Khr
                ? VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_KHR
                : VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT};
    maintenance_features.swapchainMaintenance1 = VK_TRUE;
    VkPhysicalDeviceVulkan11Features supported_vulkan11 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
    VkPhysicalDeviceVulkan12Features supported_vulkan12 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceVulkan13Features supported_vulkan13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    supported_vulkan11.pNext = &supported_vulkan12;
    supported_vulkan12.pNext = &supported_vulkan13;
    VkPhysicalDeviceFeatures2 supported_features = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &supported_vulkan11};
    vkGetPhysicalDeviceFeatures2(physical_device_, &supported_features);
    if (!supported_features.features.multiDrawIndirect ||
        !supported_features.features.drawIndirectFirstInstance ||
        !supported_features.features.shaderInt64 ||
        !supported_features.features.dualSrcBlend ||
        !supported_features.features.shaderClipDistance ||
        !supported_features.features.shaderCullDistance ||
        !supported_vulkan11.shaderDrawParameters ||
        !supported_vulkan13.shaderDemoteToHelperInvocation ||
        !supported_vulkan13.dynamicRendering ||
        !supported_vulkan13.synchronization2)
    {
        fail("vkCreateDevice", VK_ERROR_FEATURE_NOT_PRESENT,
            "R5 requires multi-draw indirect, indirect first-instance, shaderInt64, dualSrcBlend, shaderClipDistance, shaderCullDistance, shaderDrawParameters, and Vulkan 1.3 dynamic rendering and synchronization");
        return false;
    }
    // WaveActiveBitOr in deferred_light.hlsl, and WaveReadLaneFirst in rigid_surface.hlsl.
    constexpr VkSubgroupFeatureFlags subgroup_operations =
        VK_SUBGROUP_FEATURE_ARITHMETIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT;
    VkPhysicalDeviceVulkan11Properties vulkan11_properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES};
    VkPhysicalDeviceProperties2 subgroup_properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
        .pNext = &vulkan11_properties};
    vkGetPhysicalDeviceProperties2(physical_device_, &subgroup_properties);
    if ((vulkan11_properties.subgroupSupportedStages & VK_SHADER_STAGE_FRAGMENT_BIT) == 0 ||
        (vulkan11_properties.subgroupSupportedOperations & subgroup_operations) !=
            subgroup_operations)
    {
        fail("vkCreateDevice", VK_ERROR_FEATURE_NOT_PRESENT,
            "R5 requires subgroup arithmetic and ballot in fragment shaders");
        return false;
    }
    vertex_waves_ = (vulkan11_properties.subgroupSupportedStages & VK_SHADER_STAGE_VERTEX_BIT) != 0;
    const bool descriptor_indexing =
        supported_vulkan12.descriptorIndexing &&
        supported_vulkan12.runtimeDescriptorArray &&
        supported_vulkan12.descriptorBindingPartiallyBound &&
        supported_vulkan12.descriptorBindingUpdateUnusedWhilePending &&
        supported_vulkan12.descriptorBindingUniformBufferUpdateAfterBind &&
        supported_vulkan12.descriptorBindingSampledImageUpdateAfterBind &&
        supported_vulkan12.descriptorBindingStorageImageUpdateAfterBind &&
        supported_vulkan12.descriptorBindingStorageBufferUpdateAfterBind &&
        supported_vulkan12.shaderUniformBufferArrayNonUniformIndexing &&
        supported_vulkan12.shaderSampledImageArrayNonUniformIndexing &&
        supported_vulkan12.shaderStorageImageArrayNonUniformIndexing &&
        supported_vulkan12.shaderStorageBufferArrayNonUniformIndexing;
    if (!descriptor_indexing || !supported_vulkan12.drawIndirectCount ||
        !supported_vulkan12.timelineSemaphore ||
        !supported_vulkan12.bufferDeviceAddress)
    {
        fail("vkCreateDevice", VK_ERROR_FEATURE_NOT_PRESENT,
            "R5 requires Vulkan 1.2 descriptorIndexing with runtime arrays, non-uniform indexing, partially-bound and update-after-bind descriptors, plus drawIndirectCount, timelineSemaphore, and bufferDeviceAddress");
        return false;
    }
    base_sampler_anisotropy_enabled_ =
        supported_features.features.samplerAnisotropy == VK_TRUE;
    base_sampler_anisotropy_ = detail::select_base_sampler_anisotropy(
        base_sampler_anisotropy_enabled_,
        physical_device_properties_.limits.maxSamplerAnisotropy);
    VkPhysicalDeviceVulkan11Features enabled_vulkan11 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
        .shaderDrawParameters = VK_TRUE};
    VkPhysicalDeviceVulkan12Features enabled_vulkan12 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    enabled_vulkan12.descriptorIndexing = VK_TRUE;
    enabled_vulkan12.runtimeDescriptorArray = VK_TRUE;
    enabled_vulkan12.descriptorBindingPartiallyBound = VK_TRUE;
    enabled_vulkan12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    enabled_vulkan12.descriptorBindingUniformBufferUpdateAfterBind = VK_TRUE;
    enabled_vulkan12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    enabled_vulkan12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    enabled_vulkan12.descriptorBindingStorageBufferUpdateAfterBind = VK_TRUE;
    enabled_vulkan12.shaderUniformBufferArrayNonUniformIndexing = VK_TRUE;
    enabled_vulkan12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    enabled_vulkan12.shaderStorageImageArrayNonUniformIndexing = VK_TRUE;
    enabled_vulkan12.shaderStorageBufferArrayNonUniformIndexing = VK_TRUE;
    enabled_vulkan12.drawIndirectCount = VK_TRUE;
    enabled_vulkan12.timelineSemaphore = VK_TRUE;
    enabled_vulkan12.bufferDeviceAddress = VK_TRUE;
    // Optional. Without it the shaders use 32 bits.
    shader_float16_ = supported_vulkan12.shaderFloat16 == VK_TRUE;
    enabled_vulkan12.shaderFloat16 = supported_vulkan12.shaderFloat16;
    VkPhysicalDeviceVulkan13Features enabled_vulkan13 = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
        .pNext = &maintenance_features,
        .shaderDemoteToHelperInvocation = VK_TRUE,
        .synchronization2 = VK_TRUE,
        .dynamicRendering = VK_TRUE};
    enabled_vulkan11.pNext = &enabled_vulkan12;
    enabled_vulkan12.pNext = &enabled_vulkan13;
    VkPhysicalDeviceFeatures2 enabled_features = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
        .pNext = &enabled_vulkan11,
        .features = {
            // Only for SV_PrimitiveID in pixel shaders.
            .geometryShader = supported_features.features.geometryShader,
            .dualSrcBlend = VK_TRUE,
            .multiDrawIndirect = VK_TRUE,
            .drawIndirectFirstInstance = VK_TRUE,
            .samplerAnisotropy =
                base_sampler_anisotropy_enabled_ ? VK_TRUE : VK_FALSE,
            .shaderClipDistance = VK_TRUE,
            .shaderCullDistance = VK_TRUE,
            .shaderInt64 = VK_TRUE}};
    VkDeviceCreateInfo create_info = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &enabled_features,
        .queueCreateInfoCount = queue_count,
        .pQueueCreateInfos = queue_infos.data(),
        .enabledExtensionCount = static_cast<std::uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
    };
    if (!check(vkCreateDevice(physical_device_, &create_info, nullptr, &device_), "vkCreateDevice"))
        return false;
    volkLoadDevice(device_);
    emit(DiagnosticSeverity::Info, "XRAY_R5_FEATURES", VK_SUCCESS,
        "Enabled Vulkan features: descriptorIndexing, drawIndirectCount, timelineSemaphore, bufferDeviceAddress, shaderInt64%s",
        shader_float16_ ? ", shaderFloat16" : ". No shaderFloat16: the shaders use 32-bit floats");
    if (!check(memory_allocator_.initialize(instance_, physical_device_, device_,
            VK_API_VERSION_1_3, memory_budget_enabled_), "vmaCreateAllocator"))
        return false;
    if (!canonical_geometry_arena_.initialize(
            device_, memory_allocator_, FramesInFlight))
    {
        fail("canonical geometry arena", VK_ERROR_INITIALIZATION_FAILED,
            "Failed to initialize the canonical geometry arena");
        return false;
    }
    emit(base_sampler_anisotropy_enabled_ ? DiagnosticSeverity::Info :
                                           DiagnosticSeverity::Warning,
        "XRAY_R5_SAMPLER", VK_SUCCESS,
        base_sampler_anisotropy_enabled_ ?
            "R5 smp_base anisotropy enabled at %.1fx" :
            "Vulkan samplerAnisotropy is unavailable; R5 smp_base uses linear filtering",
        base_sampler_anisotropy_);

    vkGetDeviceQueue(device_, graphics_family_, 0, &graphics_queue_);
    vkGetDeviceQueue(device_, present_family_, 0, &present_queue_);
    if (graphics_queue_ == VK_NULL_HANDLE || present_queue_ == VK_NULL_HANDLE)
    {
        fail("vkGetDeviceQueue", VK_ERROR_INITIALIZATION_FAILED, "Required Vulkan queue handle is null");
        return false;
    }

    create_pipeline_cache();

    VkCommandPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = graphics_family_,
    };
    if (!check(vkCreateCommandPool(device_, &pool_info, nullptr, &command_pool_),
            "vkCreateCommandPool"))
        return false;

    VkPhysicalDeviceDescriptorIndexingProperties descriptor_indexing_properties = {
        .sType =
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
    VkPhysicalDeviceProperties2 properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
        .pNext = &descriptor_indexing_properties};
    vkGetPhysicalDeviceProperties2(physical_device_, &properties);
    const R5RenderGraphVulkanLayoutApi graph_api = {
        .create_descriptor_set_layout = vkCreateDescriptorSetLayout,
        .destroy_descriptor_set_layout = vkDestroyDescriptorSetLayout,
        .create_pipeline_layout = vkCreatePipelineLayout,
        .destroy_pipeline_layout = vkDestroyPipelineLayout,
        .create_descriptor_pool = vkCreateDescriptorPool,
        .destroy_descriptor_pool = vkDestroyDescriptorPool,
        .allocate_descriptor_sets = vkAllocateDescriptorSets,
        .update_descriptor_sets = vkUpdateDescriptorSets,
        .memory_context = &memory_allocator_,
        .allocate_memory = [](void* context, const VkMemoryRequirements* requirements,
            const char* label, R5VulkanAllocation* allocation) {
            return static_cast<R5VulkanMemoryAllocator*>(context)->allocate(
                *requirements, R5VulkanMemoryUsage::Device, label, *allocation);
        },
        .free_memory = [](void* context, R5VulkanAllocation* allocation) {
            static_cast<R5VulkanMemoryAllocator*>(context)->free(*allocation);
        },
        .create_image = vkCreateImage,
        .get_image_memory_requirements = vkGetImageMemoryRequirements,
        .bind_image_memory = [](void* context, const R5VulkanAllocation* allocation,
            VkDeviceSize offset, VkImage image) {
            return static_cast<R5VulkanMemoryAllocator*>(context)->bind_image(
                *allocation, offset, image);
        },
        .create_buffer = vkCreateBuffer,
        .get_buffer_memory_requirements = vkGetBufferMemoryRequirements,
        .bind_buffer_memory = [](void* context, const R5VulkanAllocation* allocation,
            VkDeviceSize offset, VkBuffer buffer) {
            return static_cast<R5VulkanMemoryAllocator*>(context)->bind_buffer(
                *allocation, offset, buffer);
        },
        .create_image_resource = [](void* context,
            const VkImageCreateInfo* create_info, const char* label,
            VkImage* image, R5VulkanAllocation* allocation) {
            return static_cast<R5VulkanMemoryAllocator*>(context)->create_image(
                *create_info, R5VulkanMemoryUsage::Device, label, *image,
                *allocation);
        },
        .destroy_image_resource = [](void* context, VkImage* image,
            R5VulkanAllocation* allocation) {
            static_cast<R5VulkanMemoryAllocator*>(context)->destroy_image(
                *image, *allocation);
        },
        .create_image_view = vkCreateImageView,
        .destroy_image_view = vkDestroyImageView,
        .create_buffer_resource = [](void* context,
            const VkBufferCreateInfo* create_info, const char* label,
            VkBuffer* buffer, R5VulkanAllocation* allocation) {
            return static_cast<R5VulkanMemoryAllocator*>(context)->create_buffer(
                *create_info, R5VulkanMemoryUsage::Device, label, *buffer,
                *allocation);
        },
        .destroy_buffer_resource = [](void* context, VkBuffer* buffer,
            R5VulkanAllocation* allocation) {
            static_cast<R5VulkanMemoryAllocator*>(context)->destroy_buffer(
                *buffer, *allocation);
        },
        .create_shader_module = vkCreateShaderModule,
        .destroy_shader_module = vkDestroyShaderModule,
        .pipeline_cache = pipeline_cache_,
        .create_graphics_pipelines = vkCreateGraphicsPipelines,
        .create_compute_pipelines = vkCreateComputePipelines,
        .destroy_pipeline = vkDestroyPipeline,
        .set_debug_utils_object_name = validation_enabled_ ? vkSetDebugUtilsObjectNameEXT : nullptr,
    };
    render_graph_layouts_ =
        std::make_unique<R5RenderGraphVulkanLayoutOwner>(device_, graph_api,
            r5_render_graph_vulkan_descriptor_limits(
                properties.properties, descriptor_indexing_properties),
            R5RenderGraphBindlessCapacities{}, FramesInFlight);
    return true;
}

bool VulkanCore::create_descriptor_resources()
{
  VkDescriptorSetLayoutBinding binding = {
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  VkDescriptorSetLayoutCreateInfo layout_info = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
      .bindingCount = 1,
      .pBindings = &binding,
  };
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &sampled_image_layout_),
             "vkCreateDescriptorSetLayout(sampled image)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 3> ui_bindings = {{
      {.binding = 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 6,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 7,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
  }};
  layout_info.bindingCount = static_cast<std::uint32_t>(ui_bindings.size());
  layout_info.pBindings = ui_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &ui_layout_),
             "vkCreateDescriptorSetLayout(R4 UI)"))
    return false;

  // Each combined image sampler set and each UI set uses one descriptor per type.
  const std::array<VkDescriptorPoolSize, 4> pool_sizes = {{
      {.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
       .descriptorCount = DescriptorCapacity},
      {.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
       .descriptorCount = DescriptorCapacity},
      {.type = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = DescriptorCapacity},
      {.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = DescriptorCapacity},
  }};
  VkDescriptorPoolCreateInfo pool_info = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
      .maxSets = DescriptorCapacity * 2,
      .poolSizeCount = static_cast<std::uint32_t>(pool_sizes.size()),
      .pPoolSizes = pool_sizes.data(),
  };
  if (!check(vkCreateDescriptorPool(device_, &pool_info, nullptr,
                                    &descriptor_pool_),
             "vkCreateDescriptorPool(sampled image)"))
    return false;

  VkSamplerCreateInfo sampler_info = {
      .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
      .magFilter = VK_FILTER_LINEAR,
      .minFilter = VK_FILTER_LINEAR,
      .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
      .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
      .maxAnisotropy = 1.0f,
      .minLod = 0.0f,
      .maxLod = VK_LOD_CLAMP_NONE,
  };
  if (!check(vkCreateSampler(device_, &sampler_info, nullptr, &clamp_sampler_),
             "vkCreateSampler(clamp)"))
    return false;
  sampler_info.magFilter = VK_FILTER_NEAREST;
  sampler_info.minFilter = VK_FILTER_NEAREST;
  sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  if (!check(vkCreateSampler(
          device_, &sampler_info, nullptr, &point_clamp_sampler_),
          "vkCreateSampler(point clamp)"))
    return false;
  // Every desktop GPU can filter this format, but Vulkan does not demand it.
  VkFormatProperties shadow_format = {};
  vkGetPhysicalDeviceFormatProperties(
      physical_device_, VK_FORMAT_D32_SFLOAT, &shadow_format);
  if ((shadow_format.optimalTilingFeatures &
       VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0) {
    sampler_info.magFilter = VK_FILTER_LINEAR;
    sampler_info.minFilter = VK_FILTER_LINEAR;
  }
  sampler_info.compareEnable = VK_TRUE;
  sampler_info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
  if (!check(vkCreateSampler(device_, &sampler_info, nullptr, &shadow_sampler_),
             "vkCreateSampler(shadow)"))
    return false;
  set_texture_filter(base_sampler_anisotropy_, 0.f);
  if (wrap_sampler_ == VK_NULL_HANDLE)
    return false;

  const VkBufferCreateInfo buffer_info = {
      .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
      .size = R4StaticGlobalsSize,
      .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
      .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
  };
  if (!check(vkCreateBuffer(device_, &buffer_info, nullptr,
                 &ui_constants_buffer_),
          "vkCreateBuffer(R4 UI constants)"))
    return false;
  if (!check(memory_allocator_.allocate_for_buffer(ui_constants_buffer_,
                 R5VulkanMemoryUsage::Upload, "R4 UI constants",
                 ui_constants_memory_),
          "VMA allocate(R4 UI constants)") ||
      !check(memory_allocator_.map(ui_constants_memory_, &ui_constants_mapped_),
          "vmaMapMemory(R4 UI constants)"))
  {
    return false;
  }
  ui_constants_memory_properties_ = ui_constants_memory_.properties;
  return create_material_lut() && create_neutral_light_texture() &&
      create_neutral_environment_texture();
}

bool VulkanCore::create_material_lut()
{
    constexpr std::uint32_t width = 128;
    constexpr std::uint32_t height = 256;
    constexpr std::uint32_t depth = 4;
    std::vector<std::uint16_t> pixels(
        static_cast<std::size_t>(width) * height * depth);
    for (std::uint32_t slice = 0; slice < depth; ++slice)
    {
        for (std::uint32_t y = 0; y < height; ++y)
        {
            for (std::uint32_t x = 0; x < width; ++x)
            {
                const float ld = static_cast<float>(x) /
                    static_cast<float>(width - 1);
                float ls = static_cast<float>(y) /
                        static_cast<float>(height - 1) +
                    0.000001f;
                ls *= std::pow(ld, 1.f / 32.f);
                float diffuse = 0.f;
                float specular = 0.f;
                switch (slice)
                {
                case 0:
                    diffuse = std::pow(ld, 0.75f);
                    specular = std::pow(ls, 16.f) * 0.5f;
                    break;
                case 1:
                    diffuse = std::pow(ld, 0.90f);
                    specular = std::pow(ls, 24.f);
                    break;
                case 2:
                    diffuse = ld;
                    specular = std::pow(ls * 1.01f, 128.f);
                    break;
                case 3:
                {
                    const float s0 = std::abs(
                        1.f - std::abs(0.05f * std::sin(33.f * ld) +
                            ld - ls));
                    const float s1 = std::abs(
                        1.f - std::abs(0.05f *
                                std::cos(33.f * ld * ls) +
                            ld - ls));
                    const float s2 =
                        std::abs(1.f - std::abs(ld - ls));
                    diffuse = ld;
                    specular = std::pow(
                        std::max({s0, s1, s2}), 24.f);
                    specular *= std::pow(ld, 1.f / 7.f);
                    break;
                }
                }
                int d = std::clamp(
                    static_cast<int>(std::floor(diffuse * 255.5f)), 0, 255);
                int s = std::clamp(
                    static_cast<int>(std::floor(specular * 255.5f)), 0, 255);
                if (x == width - 1 && y == height - 1)
                    d = s = 255;
                pixels[(static_cast<std::size_t>(slice) * height + y) *
                           width +
                    x] = static_cast<std::uint16_t>((s << 8) | d);
            }
        }
    }
    VkBuffer staging = VK_NULL_HANDLE;
    R5VulkanAllocation staging_memory = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    R5VulkanAllocation memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
    const auto cleanup = [&]() noexcept {
        if (command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, command_pool_, 1, &command);
        if (view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, view, nullptr);
        if (image != VK_NULL_HANDLE)
            vkDestroyImage(device_, image, nullptr);
        if (memory != VK_NULL_HANDLE)
            memory_allocator_.free(memory);
        if (staging != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, staging, nullptr);
        if (staging_memory != VK_NULL_HANDLE)
            memory_allocator_.free(staging_memory);
    };

    if (!create_uploaded_buffer(pixels.data(),
            static_cast<VkDeviceSize>(pixels.size() * sizeof(pixels[0])),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT, "R4 material LUT staging",
            staging, staging_memory))
        return false;
    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_3D,
        .format = VK_FORMAT_R8G8_UNORM,
        .extent = {.width = width, .height = height, .depth = depth},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!check(vkCreateImage(device_, &image_info, nullptr, &image),
            "vkCreateImage(R4 material LUT)"))
    {
        cleanup();
        return false;
    }
    if (!check(memory_allocator_.allocate_for_image(image,
            R5VulkanMemoryUsage::Device, "R4 material LUT", memory),
            "VMA allocate(R4 material LUT)"))
    {
        cleanup();
        return false;
    }
    const VkCommandBufferAllocateInfo command_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!check(vkAllocateCommandBuffers(
            device_, &command_info, &command),
            "vkAllocateCommandBuffers(R4 material LUT)") ||
        !check(vkBeginCommandBuffer(command, &begin_info),
            "vkBeginCommandBuffer(R4 material LUT)"))
    {
        cleanup();
        return false;
    }
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
        &barrier);
    const VkBufferImageCopy copy = {
        .imageSubresource = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .layerCount = 1,
        },
        .imageExtent = {.width = width, .height = height, .depth = depth},
    };
    vkCmdCopyBufferToImage(command, staging, image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        1, &barrier);
    if (!immediate_submit(command))
    {
        cleanup();
        return false;
    }
    vkFreeCommandBuffers(device_, command_pool_, 1, &command);
    command = VK_NULL_HANDLE;
    const VkImageViewCreateInfo view_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_3D,
        .format = VK_FORMAT_R8G8_UNORM,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    if (!check(vkCreateImageView(device_, &view_info, nullptr, &view),
            "vkCreateImageView(R4 material LUT)"))
    {
        cleanup();
        return false;
    }
    vkDestroyBuffer(device_, staging, nullptr);
    staging = VK_NULL_HANDLE;
    memory_allocator_.free(staging_memory);
    staging_memory = VK_NULL_HANDLE;
    material_lut_image_ = image;
    material_lut_memory_ = memory;
    material_lut_view_ = view;
    return true;
}

bool VulkanCore::create_neutral_light_texture()
{
    // White, and the dark grey that stands in for a texture that is not there.
    constexpr std::array<std::uint32_t, 2> pixels = {0xffffffffu, 0xff404040u};
    VkBuffer staging = VK_NULL_HANDLE;
    R5VulkanAllocation staging_memory = VK_NULL_HANDLE;
    VkImage image = VK_NULL_HANDLE;
    R5VulkanAllocation memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
    const auto cleanup = [&]() noexcept {
        if (command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, command_pool_, 1, &command);
        if (view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, view, nullptr);
        if (image != VK_NULL_HANDLE)
            vkDestroyImage(device_, image, nullptr);
        if (memory != VK_NULL_HANDLE)
            memory_allocator_.free(memory);
        if (staging != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, staging, nullptr);
        if (staging_memory != VK_NULL_HANDLE)
            memory_allocator_.free(staging_memory);
    };
    if (!create_uploaded_buffer(pixels.data(), sizeof(pixels),
            VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            "R4 neutral projected-light staging", staging,
            staging_memory))
        return false;
    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {.width = 1, .height = 1, .depth = 1},
        .mipLevels = 1,
        .arrayLayers = static_cast<std::uint32_t>(pixels.size()),
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!check(vkCreateImage(device_, &image_info, nullptr, &image),
            "vkCreateImage(R4 neutral projected light)"))
    {
        cleanup();
        return false;
    }
    if (!check(memory_allocator_.allocate_for_image(image,
            R5VulkanMemoryUsage::Device, "R4 neutral projected light",
            memory), "VMA allocate(R4 neutral projected light)"))
    {
        cleanup();
        return false;
    }
    const VkCommandBufferAllocateInfo command_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!check(vkAllocateCommandBuffers(
            device_, &command_info, &command),
            "vkAllocateCommandBuffers(R4 neutral projected light)") ||
        !check(vkBeginCommandBuffer(command, &begin_info),
            "vkBeginCommandBuffer(R4 neutral projected light)"))
    {
        cleanup();
        return false;
    }
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = static_cast<std::uint32_t>(pixels.size()),
        },
    };
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
        &barrier);
    const VkBufferImageCopy copy = {
        .imageSubresource = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .layerCount = static_cast<std::uint32_t>(pixels.size()),
        },
        .imageExtent = {.width = 1, .height = 1, .depth = 1},
    };
    vkCmdCopyBufferToImage(command, staging, image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        1, &barrier);
    if (!immediate_submit(command))
    {
        cleanup();
        return false;
    }
    vkFreeCommandBuffers(device_, command_pool_, 1, &command);
    command = VK_NULL_HANDLE;
    const VkImageViewCreateInfo view_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    if (!check(vkCreateImageView(device_, &view_info, nullptr, &view),
            "vkCreateImageView(R4 neutral projected light)"))
    {
        cleanup();
        return false;
    }
    vkDestroyBuffer(device_, staging, nullptr);
    memory_allocator_.free(staging_memory);
    neutral_light_image_ = image;
    neutral_light_memory_ = memory;
    neutral_light_view_ = view;
    VkImageViewCreateInfo placeholder_view_info = view_info;
    placeholder_view_info.subresourceRange.baseArrayLayer = 1;
    if (!check(vkCreateImageView(device_, &placeholder_view_info, nullptr,
            &placeholder_view_),
            "vkCreateImageView(texture placeholder)"))
    {
        return false;
    }
    VkImageViewCreateInfo black_view_info = view_info;
    black_view_info.components = {
        VK_COMPONENT_SWIZZLE_ZERO,
        VK_COMPONENT_SWIZZLE_ZERO,
        VK_COMPONENT_SWIZZLE_ZERO,
        VK_COMPONENT_SWIZZLE_ZERO,
    };
    if (!check(vkCreateImageView(device_, &black_view_info, nullptr,
            &neutral_black_view_),
            "vkCreateImageView(R4 neutral black)"))
    {
        return false;
    }
    black_view_info.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    if (!check(vkCreateImageView(device_, &black_view_info, nullptr,
            &neutral_black_array_view_),
            "vkCreateImageView(R4 neutral black array)"))
    {
        return false;
    }
    return true;
}

bool VulkanCore::create_neutral_environment_texture()
{
    VkImage image = VK_NULL_HANDLE;
    R5VulkanAllocation memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkCommandBuffer command = VK_NULL_HANDLE;
    const auto cleanup = [&]() noexcept {
        if (command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, command_pool_, 1, &command);
        if (view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, view, nullptr);
        if (image != VK_NULL_HANDLE)
            vkDestroyImage(device_, image, nullptr);
        if (memory != VK_NULL_HANDLE)
            memory_allocator_.free(memory);
    };
    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .extent = {.width = 1, .height = 1, .depth = 1},
        .mipLevels = 1,
        .arrayLayers = 6,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!check(vkCreateImage(device_, &image_info, nullptr, &image),
            "vkCreateImage(R4 neutral environment)"))
        return false;
    if (!check(memory_allocator_.allocate_for_image(image,
            R5VulkanMemoryUsage::Device, "R4 neutral environment", memory),
            "VMA allocate(R4 neutral environment)"))
    {
        cleanup();
        return false;
    }
    const VkCommandBufferAllocateInfo command_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1,
    };
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!check(vkAllocateCommandBuffers(
            device_, &command_info, &command),
            "vkAllocateCommandBuffers(R4 neutral environment)") ||
        !check(vkBeginCommandBuffer(command, &begin_info),
            "vkBeginCommandBuffer(R4 neutral environment)"))
    {
        cleanup();
        return false;
    }
    VkImageMemoryBarrier barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 6,
        },
    };
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
        &barrier);
    const VkClearColorValue neutral = {
        .float32 = {1.f, 1.f, 1.f, 1.f},
    };
    vkCmdClearColorImage(command, image,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &neutral, 1,
        &barrier.subresourceRange);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        1, &barrier);
    if (!immediate_submit(command))
    {
        cleanup();
        return false;
    }
    vkFreeCommandBuffers(device_, command_pool_, 1, &command);
    command = VK_NULL_HANDLE;
    const VkImageViewCreateInfo view_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = image,
        .viewType = VK_IMAGE_VIEW_TYPE_CUBE,
        .format = VK_FORMAT_R8G8B8A8_UNORM,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 6,
        },
    };
    if (!check(vkCreateImageView(device_, &view_info, nullptr, &view),
            "vkCreateImageView(R4 neutral environment)"))
    {
        cleanup();
        return false;
    }
    neutral_environment_image_ = image;
    neutral_environment_memory_ = memory;
    neutral_environment_view_ = view;
    return true;
}

bool VulkanCore::create_pipeline_layout()
{
  VkPushConstantRange push_constant = {
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
      .offset = 0,
      .size = sizeof(Matrix4x4),
  };

  VkPipelineLayoutCreateInfo create_info = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
      .setLayoutCount = 1,
      .pSetLayouts = &sampled_image_layout_,
      .pushConstantRangeCount = 1,
      .pPushConstantRanges = &push_constant,
  };
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &pipeline_layout_),
             "vkCreatePipelineLayout"))
    return false;
  create_info.pSetLayouts = &ui_layout_;
  create_info.pushConstantRangeCount = 0;
  create_info.pPushConstantRanges = nullptr;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &ui_pipeline_layout_),
             "vkCreatePipelineLayout(R4 UI)"))
    return false;
  return true;
}

void VulkanCore::set_frame_profile_cpu(
    FrameProfileStage stage, double milliseconds) noexcept
{
    FrameProfileSample& sample = frame_profiles_[frame_index_];
    const std::size_t index = static_cast<std::size_t>(stage);
    sample.cpu_ms[index] += milliseconds;
    sample.cpu_present[index] = true;

    using profiler::Phase;
    Phase phase = Phase::Count;
    switch (stage)
    {
    case FrameProfileStage::FrameFenceWait:
    case FrameProfileStage::PresentFenceWait:
    case FrameProfileStage::ImageFenceWait: phase = Phase::WaitForGpu; break;
    case FrameProfileStage::AcquireImage: phase = Phase::AcquireImage; break;
    case FrameProfileStage::SceneUpload: phase = Phase::SceneUpload; break;
    case FrameProfileStage::GraphRecord: phase = Phase::RecordGraph; break;
    case FrameProfileStage::QueueSubmit: phase = Phase::Submit; break;
    case FrameProfileStage::QueuePresent: phase = Phase::Present; break;
    default: break;
    }
    if (phase != Phase::Count)
        profiler::frame_history().add(phase, milliseconds);

    // The others contain zones or are reported late, so they have a zone of
    // their own where they are measured.
    if (profiler::active() && stage != FrameProfileStage::FrameFenceWait &&
        stage != FrameProfileStage::SceneUpload && stage != FrameProfileStage::GraphRecord)
    {
        const auto end = profiler::Clock::now();
        profiler::add_zone(frame_profile_stage_name(stage),
            end - std::chrono::duration_cast<profiler::Clock::duration>(
                std::chrono::duration<double, std::milli>(milliseconds)), end);
    }
}

bool VulkanCore::read_gpu_time(std::uint64_t& gpu, profiler::Clock::time_point& cpu) noexcept
{
    if (!calibrated_timestamps_enabled_)
        return false;
    const VkCalibratedTimestampInfoEXT info = {
        .sType = VK_STRUCTURE_TYPE_CALIBRATED_TIMESTAMP_INFO_EXT,
        .timeDomain = VK_TIME_DOMAIN_DEVICE_EXT};
    // The attempt that took the shortest time is the most exact one.
    auto shortest = profiler::Clock::duration::max();
    for (int attempt = 0; attempt != 3; ++attempt)
    {
        std::uint64_t timestamp = 0;
        std::uint64_t deviation = 0;
        const auto before = profiler::Clock::now();
        if (vkGetCalibratedTimestampsEXT(device_, 1, &info, &timestamp, &deviation) != VK_SUCCESS)
            return false;
        const auto duration = profiler::Clock::now() - before;
        if (duration < shortest)
        {
            shortest = duration;
            cpu = before + duration / 2;
            gpu = timestamp;
        }
    }
    return true;
}

bool VulkanCore::synchronize_profiler_clock() noexcept
{
    std::uint64_t gpu = 0;
    profiler::Clock::time_point cpu;
    if (!profiler::active() || !read_gpu_time(gpu, cpu))
        return false;
    profiler_nanoseconds_ += static_cast<std::int64_t>(static_cast<double>(
        detail::elapsed_timestamp(profiler_timestamp_, gpu, timestamp_valid_bits_)) *
        physical_device_properties_.limits.timestampPeriod);
    profiler_timestamp_ = gpu;
    profiler::set_gpu_clock(profiler_nanoseconds_, cpu);
    return true;
}

R5VulkanHeapBudget VulkanCore::video_memory() const noexcept
{
    R5VulkanHeapBudget sum;
    for (const R5VulkanHeapBudget& heap : memory_allocator_.heap_budgets())
    {
        sum.allocation_count += heap.allocation_count;
        sum.allocation_bytes += heap.allocation_bytes;
        sum.usage += heap.usage;
        sum.budget += heap.budget;
    }
    return sum;
}

void VulkanCore::sample_gpu_clock() noexcept
try
{
    VkPhysicalDeviceDrmPropertiesEXT drm = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRM_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &drm};
    vkGetPhysicalDeviceProperties2(physical_device_, &properties);
    if (!drm.hasPrimary)
        return;
    profiler::GpuClockFiles files("/sys", drm.primaryMajor, drm.primaryMinor);
    if (files.available())
        gpu_clock_sampler_ = std::make_unique<profiler::GpuClockSampler>(std::move(files));
}
catch (...)
{
    // Only captures and rs_stats use it.
}

const profiler::GpuClockFiles* VulkanCore::gpu_clock_files() const noexcept
{
    return gpu_clock_sampler_ ? &gpu_clock_sampler_->files() : nullptr;
}

std::string VulkanCore::driver_description() const
{
    VkPhysicalDeviceDriverProperties driver = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 properties = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &driver};
    if (physical_device_ != VK_NULL_HANDLE)
        vkGetPhysicalDeviceProperties2(physical_device_, &properties);
    return std::string(driver.driverName) + " " + driver.driverInfo;
}

bool VulkanCore::take_capture(std::vector<CapturedImage>& images) noexcept
{
    if (!std::exchange(capture_ready_, false))
        return false;
    images = std::exchange(captured_images_, {});
    return true;
}

void VulkanCore::plot_memory() noexcept
{
    if (!profiler::active())
        return;
    profiler::plot_bytes("Video memory", video_memory().usage);
    profiler::plot_bytes("Texture memory", texture_bytes());
}

void VulkanCore::report_frame_profile() noexcept
{
    emit(DiagnosticSeverity::Info, "XRAY_R5_FRAME_PROFILE", VK_SUCCESS,
        "Completed-frame timings over %llu frames (CPU avg/max ms; GPU node avg/max ms)",
        static_cast<unsigned long long>(frame_profile_samples_));
    for (std::size_t index = 0; index < frame_profile_cpu_.size(); ++index)
    {
        const FrameProfileMetric& metric = frame_profile_cpu_[index];
        if (metric.samples == 0)
            continue;
        emit(DiagnosticSeverity::Info, "XRAY_R5_FRAME_PROFILE", VK_SUCCESS,
            "setup %-20s cpu %.3f / %.3f ms (%llu samples)",
            frame_profile_stage_name(static_cast<FrameProfileStage>(index)),
            metric.total_ms / metric.samples,
            metric.maximum_ms,
            static_cast<unsigned long long>(metric.samples));
    }
    for (const FrameProfileNodeMetric& node : frame_profile_nodes_)
    {
        const double cpu_average = node.cpu.samples == 0 ? 0.0 :
            node.cpu.total_ms / node.cpu.samples;
        if (node.gpu.samples != 0)
        {
            emit(DiagnosticSeverity::Info, "XRAY_R5_FRAME_PROFILE", VK_SUCCESS,
                "node  %-20s cpu %.3f / %.3f ms; gpu %.3f / %.3f ms (%llu samples)",
                node.name.c_str(), cpu_average, node.cpu.maximum_ms,
                node.gpu.total_ms / node.gpu.samples, node.gpu.maximum_ms,
                static_cast<unsigned long long>(node.gpu.samples));
        }
        else
        {
            emit(DiagnosticSeverity::Info, "XRAY_R5_FRAME_PROFILE", VK_SUCCESS,
                "node  %-20s cpu %.3f / %.3f ms; gpu unavailable (%llu samples)",
                node.name.c_str(), cpu_average, node.cpu.maximum_ms,
                static_cast<unsigned long long>(node.cpu.samples));
        }
    }
    frame_profile_cpu_ = {};
    frame_profile_nodes_.clear();
    frame_profile_samples_ = 0;
}

void VulkanCore::collect_frame_profile(std::uint32_t frame_index) noexcept
{
    FrameProfileSample& sample = frame_profiles_[frame_index];
    if (!sample.submitted)
        return;
    try
    {
        std::vector<std::uint64_t> timestamps(sample.query_count);
        bool gpu_results_available = sample.query_count == 0;
        if (sample.query_count != 0 && sample.query_pool != VK_NULL_HANDLE)
        {
            const VkResult result = vkGetQueryPoolResults(device_,
                sample.query_pool, 0, sample.query_count,
                timestamps.size() * sizeof(std::uint64_t), timestamps.data(),
                sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT);
            gpu_results_available = result == VK_SUCCESS;
            if (result != VK_SUCCESS)
            {
                emit(DiagnosticSeverity::Warning, "XRAY_R5_FRAME_PROFILE",
                    result, "GPU timestamp results were unavailable; continuing with CPU timings");
            }
        }
        if (gpu_results_available && sample.query_count >= 2)
        {
            const std::uint64_t end = timestamps[sample.query_count - 1];
            const auto milliseconds = [this](std::uint64_t from, std::uint64_t to) {
                return R5InputPacer::Milliseconds(static_cast<double>(
                    detail::elapsed_timestamp(from, to, timestamp_valid_bits_)) *
                    physical_device_properties_.limits.timestampPeriod / 1'000'000.0);
            };
            const R5InputPacer::Milliseconds gpu_time = milliseconds(timestamps.front(), end);
            double input_delay = -1;
            std::uint64_t gpu_now = 0;
            profiler::Clock::time_point now;
            if (read_gpu_time(gpu_now, now))
            {
                const auto finished = now - std::chrono::duration_cast<profiler::Clock::duration>(
                    milliseconds(end, gpu_now));
                input_pacer_.frame_finished(finished, gpu_time);
                if (sample.input_time)
                    input_delay = R5InputPacer::Milliseconds(finished - *sample.input_time).count();
            }
            profiler::frame_history().set_gpu_time(
                sample.history_number, gpu_time.count(), input_delay);
            detail::update_frame_statistics_metric(frame_statistics_.gpu, gpu_time.count());
        }
        else
            frame_statistics_.gpu.available = false;
        const bool profile_gpu = gpu_results_available && synchronize_profiler_clock();
        // The profiler wants to know when a node ran, not only how long.
        const auto profiler_time = [this](std::uint64_t timestamp) {
            return profiler_nanoseconds_ - static_cast<std::int64_t>(static_cast<double>(
                detail::elapsed_timestamp(timestamp, profiler_timestamp_, timestamp_valid_bits_)) *
                physical_device_properties_.limits.timestampPeriod);
        };
        for (FrameStatisticsMetric& metric : frame_statistics_.cpu)
            metric.available = false;
        for (FrameStatisticsNode& node : frame_statistics_.nodes)
        {
            node.active = false;
            node.cpu.available = false;
            node.gpu.available = false;
        }
        for (std::size_t index = 0; index < sample.cpu_ms.size(); ++index)
        {
            if (!sample.cpu_present[index])
                continue;
            FrameProfileMetric& metric = frame_profile_cpu_[index];
            metric.total_ms += sample.cpu_ms[index];
            metric.maximum_ms = std::max(metric.maximum_ms, sample.cpu_ms[index]);
            ++metric.samples;
            detail::update_frame_statistics_metric(
                frame_statistics_.cpu[index], sample.cpu_ms[index]);
        }
        std::uint64_t previous_end = timestamps.empty() ? 0 : timestamps.front();
        for (const FrameProfileNodeSample& node_sample : sample.nodes)
        {
            auto metric = std::ranges::find(frame_profile_nodes_,
                node_sample.name, &FrameProfileNodeMetric::name);
            if (metric == frame_profile_nodes_.end())
            {
                frame_profile_nodes_.push_back({.name = node_sample.name});
                metric = std::prev(frame_profile_nodes_.end());
            }
            metric->cpu.total_ms += node_sample.cpu_ms;
            metric->cpu.maximum_ms =
                std::max(metric->cpu.maximum_ms, node_sample.cpu_ms);
            ++metric->cpu.samples;
            auto displayed = std::ranges::find(frame_statistics_.nodes,
                node_sample.name, &FrameStatisticsNode::name);
            if (displayed == frame_statistics_.nodes.end())
            {
                frame_statistics_.nodes.push_back({.name = node_sample.name});
                displayed = std::prev(frame_statistics_.nodes.end());
            }
            displayed->active = true;
            detail::update_frame_statistics_metric(
                displayed->cpu, node_sample.cpu_ms);
            if (gpu_results_available && sample.query_count >= 2 &&
                node_sample.query_index <= sample.query_count - 2)
            {
                const std::uint64_t end = timestamps[node_sample.query_index + 1];
                const std::uint64_t own = detail::own_timestamp(
                    timestamps[node_sample.query_index], end, previous_end, timestamp_valid_bits_);
                const std::uint64_t begin = end - own;
                previous_end = end;
                const double gpu_ms = static_cast<double>(own) *
                    physical_device_properties_.limits.timestampPeriod / 1'000'000.0;
                metric->gpu.total_ms += gpu_ms;
                metric->gpu.maximum_ms = std::max(metric->gpu.maximum_ms, gpu_ms);
                ++metric->gpu.samples;
                detail::update_frame_statistics_metric(displayed->gpu, gpu_ms);
                if (profile_gpu)
                {
                    profiler::add_gpu_zone(node_sample.name,
                        profiler_time(begin), profiler_time(end));
                }
            }
        }
        ++frame_statistics_.completed_frames;
        ++frame_profile_samples_;
        if (frame_profile_samples_ >= FrameProfileReportInterval)
            report_frame_profile();
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Warning, "XRAY_R5_FRAME_PROFILE",
            VK_ERROR_OUT_OF_HOST_MEMORY,
            "Frame timing aggregation failed; the renderer will continue");
    }
    sample.cpu_ms = {};
    sample.cpu_present = {};
    sample.nodes.clear();
    sample.query_count = 0;
    sample.submitted = false;
}

bool VulkanCore::create_sync_objects()
{
  const VkSemaphoreCreateInfo semaphore_info = {
      .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
  VkFenceCreateInfo fence_info = {
      .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
      .flags = VK_FENCE_CREATE_SIGNALED_BIT,
  };

  for (FrameSync &frame : frames_) {
    if (!check(vkCreateSemaphore(device_, &semaphore_info, nullptr,
                                 &frame.image_available),
               "vkCreateSemaphore(acquire)") ||
        !check(vkCreateFence(device_, &fence_info, nullptr, &frame.in_flight),
               "vkCreateFence")) {
      return false;
    }
    }

    std::uint32_t queue_family_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(
        physical_device_, &queue_family_count, nullptr);
    std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
    vkGetPhysicalDeviceQueueFamilyProperties(
        physical_device_, &queue_family_count, queue_families.data());
    timestamp_valid_bits_ = graphics_family_ < queue_families.size() ?
        queue_families[graphics_family_].timestampValidBits : 0;
    frame_profile_gpu_enabled_ = timestamp_valid_bits_ != 0 &&
        physical_device_properties_.limits.timestampPeriod > 0.0f;
    if (frame_profile_gpu_enabled_)
    {
        const VkQueryPoolCreateInfo query_info = {
            .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
            .queryType = VK_QUERY_TYPE_TIMESTAMP,
            .queryCount = FrameProfileQueryCount,
        };
        for (FrameProfileSample& profile : frame_profiles_)
        {
            const VkResult result = vkCreateQueryPool(
                device_, &query_info, nullptr, &profile.query_pool);
            if (result == VK_SUCCESS)
                continue;
            for (FrameProfileSample& created : frame_profiles_)
            {
                if (created.query_pool != VK_NULL_HANDLE)
                    vkDestroyQueryPool(device_, created.query_pool, nullptr);
                created.query_pool = VK_NULL_HANDLE;
            }
            frame_profile_gpu_enabled_ = false;
            emit(DiagnosticSeverity::Warning, "XRAY_R5_FRAME_PROFILE", result,
                "GPU timestamp query creation failed; continuing with CPU timings");
            break;
        }
    }
    return true;
}

bool VulkanCore::create_uploaded_buffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage,
    const char* label, VkBuffer& buffer, R5VulkanAllocation& memory) noexcept
{
    VkBuffer new_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation new_memory = VK_NULL_HANDLE;
    VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = size,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };

    char operation[96] = {};
    std::snprintf(operation, sizeof(operation), "vkCreateBuffer(%s)", label);
    if (!check(vkCreateBuffer(device_, &buffer_info, nullptr, &new_buffer), operation))
        return false;

    VkMemoryPropertyFlags memory_flags = 0;
    std::snprintf(operation, sizeof(operation), "VMA allocate(%s)", label);
    if (!check(memory_allocator_.allocate_for_buffer(new_buffer,
            R5VulkanMemoryUsage::Upload, label, new_memory), operation))
    {
        vkDestroyBuffer(device_, new_buffer, nullptr);
        return false;
    }
    memory_flags = new_memory.properties;

    void* mapped = nullptr;
    std::snprintf(operation, sizeof(operation), "vmaMapMemory(%s)", label);
    if (!check(memory_allocator_.map(new_memory, &mapped), operation))
    {
        vkDestroyBuffer(device_, new_buffer, nullptr);
        memory_allocator_.free(new_memory);
        return false;
    }
    std::memcpy(mapped, data, static_cast<std::size_t>(size));
    if (!(memory_flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
      if (!check(memory_allocator_.flush(new_memory),
                 "vmaFlushAllocation")) {
        memory_allocator_.unmap(new_memory);
        vkDestroyBuffer(device_, new_buffer, nullptr);
        memory_allocator_.free(new_memory);
        return false;
      }
    }
    memory_allocator_.unmap(new_memory);
    buffer = new_buffer;
    memory = new_memory;
    return true;
}

bool VulkanCore::collect_retired_geometry() noexcept
{
    if (retired_geometry_.empty())
        return true;
    std::uint64_t completed_value = 0;
    if (!check(vkGetSemaphoreCounterValue(device_, graphics_timeline_, &completed_value),
            "vkGetSemaphoreCounterValue(retired geometry)"))
        return false;
    std::uint64_t reclaimed = 0;
    std::erase_if(retired_geometry_, [&](const RetiredGeometry& retired)
    {
        if (retired.timeline_value > completed_value)
            return false;
        reclaimed += canonical_geometry_arena_.release(retired.addresses);
        return true;
    });
    if (reclaimed != 0)
    {
        const auto arena = canonical_geometry_arena_.statistics();
        emit(DiagnosticSeverity::Info, "XRAY_R5_GEOMETRY_ARENA", VK_SUCCESS,
            "Reclaimed %.1f MiB of unused geometry memory; %u chunks, %.1f MiB remain",
            static_cast<double>(reclaimed) / (1024.0 * 1024.0),
            arena.device.chunk_count,
            static_cast<double>(arena.device.allocated_bytes) / (1024.0 * 1024.0));
    }
    return true;
}

Status VulkanCore::create_swapchain(const FrameWindowState& state, bool recreation)
{
    if (detail::surface_suspended(state))
        return Status::Skipped;

    VkSurfaceCapabilitiesKHR capabilities = {};
    if (!check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &capabilities),
            "vkGetPhysicalDeviceSurfaceCapabilitiesKHR"))
        return Status::Fatal;
    if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT))
        return fail("XRAY_R5_V1", VK_ERROR_FEATURE_NOT_PRESENT,
            "Surface swapchain images do not support color attachments");

    std::vector<VkSurfaceFormatKHR> formats;
    VkResult result = enumerate<VkSurfaceFormatKHR>(
        [this](std::uint32_t* count, VkSurfaceFormatKHR* values)
        {
            return vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, count, values);
        }, formats);
    if (!check(result, "vkGetPhysicalDeviceSurfaceFormatsKHR"))
        return Status::Fatal;

    std::vector<VkPresentModeKHR> modes;
    result = enumerate<VkPresentModeKHR>(
        [this](std::uint32_t* count, VkPresentModeKHR* values)
        {
            return vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, count, values);
        }, modes);
    if (!check(result, "vkGetPhysicalDeviceSurfacePresentModesKHR"))
        return Status::Fatal;
    if (formats.empty() || modes.empty())
        return fail("XRAY_R5_V1", VK_ERROR_FEATURE_NOT_PRESENT,
            "Surface has no usable formats or present modes");

    const VkExtent2D extent = detail::choose_extent(capabilities, state.pixel_extent);
    if (extent.width == 0 || extent.height == 0)
      return Status::Skipped;
    const R5FrameRecipe new_frame_recipe_description =
        r5_unlit_frame_recipe();
    if (!ui_constants_mapped_)
        return fail("create_swapchain", VK_ERROR_INITIALIZATION_FAILED,
            "R4 UI constants are not mapped");
    std::memset(ui_constants_mapped_, 0,
        static_cast<std::size_t>(R4StaticGlobalsSize));
    const std::array<float, 4> screen_resolution = {
        static_cast<float>(extent.width),
        static_cast<float>(extent.height),
        1.0f / static_cast<float>(extent.width),
        1.0f / static_cast<float>(extent.height),
    };
    std::memcpy(static_cast<std::byte*>(ui_constants_mapped_) +
            R4ScreenResolutionOffset,
        screen_resolution.data(), sizeof(screen_resolution));
    if (!(ui_constants_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(ui_constants_memory_),
                "vmaFlushAllocation(R4 UI constants)"))
            return Status::Fatal;
    }
    const VkSurfaceFormatKHR format = detail::choose_surface_format(formats);
    const VkPresentModeKHR present_mode = detail::choose_present_mode(modes, state.vsync);
    const std::uint32_t image_count = detail::choose_image_count(capabilities);
    const bool transfer_source_supported =
        (capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;

    constexpr R5SurfaceContract surface_contract = r5_r4_surface_contract();
    const VkFormat depth_format = surface_contract.depth_coverage_format;
    VkFormatProperties depth_properties = {};
    vkGetPhysicalDeviceFormatProperties(
        physical_device_, depth_format, &depth_properties);
    if (!(depth_properties.optimalTilingFeatures &
            VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT))
        return fail("vkGetPhysicalDeviceFormatProperties", VK_ERROR_FORMAT_NOT_SUPPORTED,
            "R5 requires the R4 D24S8 depth/coverage surface");

    constexpr VkFormat gbuffer_position_format =
        surface_contract.position_normal_material_format;
    VkFormatProperties gbuffer_position_properties = {};
    vkGetPhysicalDeviceFormatProperties(physical_device_,
        gbuffer_position_format, &gbuffer_position_properties);
    const VkFormatFeatureFlags gbuffer_position_required =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((gbuffer_position_properties.optimalTilingFeatures &
            gbuffer_position_required) != gbuffer_position_required)
    {
        return fail("vkGetPhysicalDeviceFormatProperties",
            VK_ERROR_FORMAT_NOT_SUPPORTED,
            "The R5 position G-buffer format lacks color-attachment or sampled-image support");
    }
    constexpr VkFormat gbuffer_albedo_format =
        surface_contract.albedo_gloss_format;
    constexpr VkFormat scene_color_format =
        VK_FORMAT_R16G16B16A16_SFLOAT;
    constexpr VkFormat light_accumulator_format =
        VK_FORMAT_R16G16B16A16_SFLOAT;
    VkFormatProperties gbuffer_albedo_properties = {};
    vkGetPhysicalDeviceFormatProperties(
        physical_device_, gbuffer_albedo_format, &gbuffer_albedo_properties);
    const VkFormatFeatureFlags gbuffer_albedo_required =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((gbuffer_albedo_properties.optimalTilingFeatures &
            gbuffer_albedo_required) != gbuffer_albedo_required)
    {
        return fail("vkGetPhysicalDeviceFormatProperties",
            VK_ERROR_FORMAT_NOT_SUPPORTED,
            "The R4 albedo/gloss format lacks color-attachment or sampled-image support");
    }
    VkFormatProperties scene_color_properties = {};
    vkGetPhysicalDeviceFormatProperties(
        physical_device_, scene_color_format, &scene_color_properties);
    const VkFormatFeatureFlags scene_color_required =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((scene_color_properties.optimalTilingFeatures &
            scene_color_required) != scene_color_required)
    {
        return fail("vkGetPhysicalDeviceFormatProperties",
            VK_ERROR_FORMAT_NOT_SUPPORTED,
            "The R4 composed-scene format lacks color-attachment or sampled-image support");
    }

    MainPassCompatibility new_main_pass;
    if (!main_color_format(scene_color_format, new_main_pass.color_format) ||
        !main_depth_format(depth_format, new_main_pass.depth_format))
    {
        return fail("create_swapchain", VK_ERROR_FORMAT_NOT_SUPPORTED,
            "R5 bootstrap world pipeline does not support the selected main-pass formats");
    }
    new_main_pass.samples = SampleCount::One;
    const VertexLayout world_layout = vertex_position_color_layout();
    const VertexLayout sampled_world_layout = vertex_position_texcoord_layout();

    const std::array<std::uint32_t, 2> families = { graphics_family_, present_family_ };
    VkSwapchainCreateInfoKHR create_info = {
        .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = surface_,
        .minImageCount = image_count,
        .imageFormat = format.format,
        .imageColorSpace = format.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage =
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
            (transfer_source_supported ? VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                                       : VkImageUsageFlags{0}),
        .imageSharingMode = graphics_family_ == present_family_
                                ? VK_SHARING_MODE_EXCLUSIVE
                                : VK_SHARING_MODE_CONCURRENT,
        .queueFamilyIndexCount = graphics_family_ == present_family_ ? 0u : 2u,
        .pQueueFamilyIndices =
            graphics_family_ == present_family_ ? nullptr : families.data(),
        .preTransform = capabilities.currentTransform,
        .compositeAlpha = detail::choose_composite_alpha(capabilities),
        .presentMode = present_mode,
        .clipped = VK_TRUE,
        .oldSwapchain = swapchain_,
    };

    VkSwapchainKHR new_swapchain = VK_NULL_HANDLE;
    if (!check(vkCreateSwapchainKHR(device_, &create_info, nullptr, &new_swapchain), "vkCreateSwapchainKHR"))
        return Status::Fatal;

    std::vector<VkImage> new_images;
    std::vector<VkImageView> new_image_views;
    VkRenderPass new_render_pass = VK_NULL_HANDLE;
    VkPipeline new_pipeline = VK_NULL_HANDLE;
    VkPipeline new_sampled_opaque_pipeline = VK_NULL_HANDLE;
    std::array<VkPipeline, 2> new_ui_pipelines = {};
    std::vector<VkCommandBuffer> new_commands;
    std::vector<VkFence> new_image_in_flight;
    std::vector<VkSemaphore> new_render_finished;
    std::vector<VkFence> new_present_fences;
    std::vector<bool> new_present_fence_pending;
    bool new_commands_allocated = false;
    const auto clean_new_swapchain = [&]() noexcept
    {
        if (new_commands_allocated)
        {
            vkFreeCommandBuffers(device_, command_pool_, static_cast<std::uint32_t>(new_commands.size()),
                new_commands.data());
            new_commands_allocated = false;
        }
        new_commands.clear();
        for (VkSemaphore semaphore : new_render_finished)
        {
            if (semaphore != VK_NULL_HANDLE)
                vkDestroySemaphore(device_, semaphore, nullptr);
        }
        new_render_finished.clear();
        for (VkFence fence : new_present_fences)
        {
            if (fence != VK_NULL_HANDLE)
                vkDestroyFence(device_, fence, nullptr);
        }
        new_present_fences.clear();
        new_present_fence_pending.clear();
        for (VkPipeline& ui_pipeline : new_ui_pipelines)
        {
            if (ui_pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, ui_pipeline, nullptr);
            ui_pipeline = VK_NULL_HANDLE;
        }
        if (new_sampled_opaque_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_sampled_opaque_pipeline, nullptr);
            new_sampled_opaque_pipeline = VK_NULL_HANDLE;
        }
        if (new_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_pipeline, nullptr);
            new_pipeline = VK_NULL_HANDLE;
        }
        if (new_render_pass != VK_NULL_HANDLE)
        {
            vkDestroyRenderPass(device_, new_render_pass, nullptr);
            new_render_pass = VK_NULL_HANDLE;
        }
        for (VkImageView view : new_image_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_image_views.clear();
        if (new_swapchain != VK_NULL_HANDLE)
        {
            vkDestroySwapchainKHR(device_, new_swapchain, nullptr);
            new_swapchain = VK_NULL_HANDLE;
        }
    };

    try
    {
        result = enumerate<VkImage>(
            [this, new_swapchain](std::uint32_t* count, VkImage* values)
            {
                return vkGetSwapchainImagesKHR(device_, new_swapchain, count, values);
            }, new_images);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkGetSwapchainImagesKHR");
            return Status::Fatal;
        }
        if (new_images.empty())
        {
            clean_new_swapchain();
            return fail("vkGetSwapchainImagesKHR", VK_ERROR_INITIALIZATION_FAILED,
                "Swapchain returned no images");
        }

        new_image_views.resize(new_images.size(), VK_NULL_HANDLE);
        new_commands.resize(new_images.size(), VK_NULL_HANDLE);
        new_image_in_flight.resize(new_images.size(), VK_NULL_HANDLE);
        new_render_finished.resize(new_images.size(), VK_NULL_HANDLE);
        new_present_fences.resize(new_images.size(), VK_NULL_HANDLE);
        new_present_fence_pending.resize(new_images.size(), false);

        for (std::size_t index = 0; index < new_images.size(); ++index)
        {
          VkImageViewCreateInfo view_info = {
              .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
              .image = new_images[index],
              .viewType = VK_IMAGE_VIEW_TYPE_2D,
              .format = format.format,
              .components = {
                  .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                             .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                             .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                             .a = VK_COMPONENT_SWIZZLE_IDENTITY},
              .subresourceRange = {
                  .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                   .levelCount = 1,
                                   .layerCount = 1},
          };
          if (!check(vkCreateImageView(device_, &view_info, nullptr,
                                       &new_image_views[index]),
                     "vkCreateImageView(color)")) {
            clean_new_swapchain();
            return Status::Fatal;
          }
        }

        std::array<VkAttachmentDescription, 5> attachments = {};
        const R5FrameResourceDeclaration* scene_color_resource =
            find_r5_frame_resource(new_frame_recipe_description,
                R5FrameResource::SceneColor);
        const R5FrameResourceDeclaration* position_resource =
            find_r5_frame_resource(new_frame_recipe_description,
                R5FrameResource::PositionNormalMaterial);
        const R5FrameResourceDeclaration* albedo_resource =
            find_r5_frame_resource(new_frame_recipe_description,
                R5FrameResource::AlbedoGloss);
        const R5FrameResourceDeclaration* depth_resource =
            find_r5_frame_resource(new_frame_recipe_description,
                R5FrameResource::DepthCoverage);
        const R5FrameResourceDeclaration* light_accumulator_resource =
            find_r5_frame_resource(new_frame_recipe_description,
                R5FrameResource::LightAccumulator);
        if (!scene_color_resource || !position_resource || !albedo_resource ||
            !depth_resource || !light_accumulator_resource)
        {
            clean_new_swapchain();
            return fail("create_swapchain", VK_ERROR_INITIALIZATION_FAILED,
                "The R5 frame recipe omits a current unlit attachment");
        }
        attachments[0].format = scene_color_format;
        attachments[0].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[0].initialLayout = scene_color_resource->initial_layout;
        attachments[0].finalLayout = scene_color_resource->final_layout;
        attachments[1].format = gbuffer_position_format;
        attachments[1].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[1].initialLayout = position_resource->initial_layout;
        attachments[1].finalLayout = position_resource->final_layout;
        attachments[2].format = gbuffer_albedo_format;
        attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[2].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[2].initialLayout = albedo_resource->initial_layout;
        attachments[2].finalLayout = albedo_resource->final_layout;
        attachments[3].format = depth_format;
        attachments[3].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[3].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[3].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[3].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[3].stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[3].initialLayout = depth_resource->initial_layout;
        attachments[3].finalLayout = depth_resource->final_layout;
        attachments[4].format = light_accumulator_format;
        attachments[4].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[4].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[4].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[4].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[4].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[4].initialLayout =
            light_accumulator_resource->initial_layout;
        attachments[4].finalLayout =
            light_accumulator_resource->final_layout;
        const std::array<VkAttachmentReference, 2> gbuffer_references = {{
            {.attachment = 1,
             .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
            {.attachment = 2,
             .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
        }};
        const VkAttachmentReference main_color_reference = {
            .attachment = 0,
            .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const VkAttachmentReference depth_reference = {
            .attachment = 3,
            .layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        const VkAttachmentReference light_accumulator_reference = {
            .attachment = 4,
            .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const std::array<VkAttachmentReference, 2>
            lighting_input_references = {{
                {.attachment = 1,
                 .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {.attachment = 2,
                 .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            }};
        const std::array<VkAttachmentReference, 3>
            combine_input_references = {{
                {.attachment = 1,
                 .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {.attachment = 2,
                 .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {.attachment = 4,
                 .layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            }};
        std::array<VkSubpassDescription, 3> subpasses = {};
        subpasses[0].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpasses[0].colorAttachmentCount = static_cast<std::uint32_t>(gbuffer_references.size());
        subpasses[0].pColorAttachments = gbuffer_references.data();
        subpasses[0].pDepthStencilAttachment = &depth_reference;
        subpasses[1].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpasses[1].colorAttachmentCount = 1;
        subpasses[1].pColorAttachments = &light_accumulator_reference;
        subpasses[1].inputAttachmentCount =
            static_cast<std::uint32_t>(lighting_input_references.size());
        subpasses[1].pInputAttachments = lighting_input_references.data();
        subpasses[1].pDepthStencilAttachment = &depth_reference;
        subpasses[2].pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpasses[2].colorAttachmentCount = 1;
        subpasses[2].pColorAttachments = &main_color_reference;
        subpasses[2].inputAttachmentCount =
            static_cast<std::uint32_t>(combine_input_references.size());
        subpasses[2].pInputAttachments = combine_input_references.data();
        subpasses[2].pDepthStencilAttachment = &depth_reference;
        std::array<VkSubpassDependency, 4> dependencies = {};
        dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[0].dstSubpass = 0;
        dependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependencies[0].dstStageMask = dependencies[0].srcStageMask;
        dependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].srcSubpass = 0;
        dependencies[1].dstSubpass = 1;
        dependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dependencies[1].dstStageMask =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dependencies[1].dstAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
            VK_ACCESS_SHADER_READ_BIT;
        dependencies[2] = dependencies[1];
        dependencies[2].srcSubpass = 1;
        dependencies[2].dstSubpass = 2;
        dependencies[3].srcSubpass = 2;
        dependencies[3].dstSubpass = VK_SUBPASS_EXTERNAL;
        dependencies[3].srcStageMask =
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependencies[3].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        dependencies[3].srcAccessMask =
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        dependencies[3].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo render_pass_info = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
            .attachmentCount = static_cast<std::uint32_t>(attachments.size()),
            .pAttachments = attachments.data(),
            .subpassCount = static_cast<std::uint32_t>(subpasses.size()),
            .pSubpasses = subpasses.data(),
            .dependencyCount = static_cast<std::uint32_t>(dependencies.size()),
            .pDependencies = dependencies.data(),
        };
        if (!check(vkCreateRenderPass(device_, &render_pass_info, nullptr, &new_render_pass),
                "vkCreateRenderPass"))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }

        VkShaderModule vertex_shader = VK_NULL_HANDLE;
        VkShaderModule fragment_shader = VK_NULL_HANDLE;
        VkShaderModuleCreateInfo shader_info = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = sizeof(BootstrapVertexSpirv),
            .pCode = BootstrapVertexSpirv,
        };
        if (!check(vkCreateShaderModule(device_, &shader_info, nullptr, &vertex_shader),
                "vkCreateShaderModule(vertex)"))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_info.codeSize = sizeof(BootstrapFragmentSpirv);
        shader_info.pCode = BootstrapFragmentSpirv;
        if (!check(vkCreateShaderModule(device_, &shader_info, nullptr, &fragment_shader),
                "vkCreateShaderModule(fragment)"))
        {
            vkDestroyShaderModule(device_, vertex_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }

        std::array<VkPipelineShaderStageCreateInfo, 2> shader_stages = {{
            {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
             .stage = VK_SHADER_STAGE_VERTEX_BIT,
             .module = vertex_shader,
             .pName = "main"},
            {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
             .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
             .module = fragment_shader,
             .pName = "main"},
        }};
        const VkVertexInputBindingDescription binding = {
            .binding = 0,
            .stride = world_layout.stride,
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, VertexLayout::MaxAttributes> attributes = {};
        for (std::uint32_t index = 0; index < world_layout.attribute_count; ++index)
        {
          attributes[index] = {
              .location = index,
              .binding = 0,
              .format = vertex_format(world_layout.attributes[index].format),
              .offset = world_layout.attributes[index].offset};
        }
        VkPipelineVertexInputStateCreateInfo vertex_input = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
            .vertexBindingDescriptionCount = 1,
            .pVertexBindingDescriptions = &binding,
            .vertexAttributeDescriptionCount =
                static_cast<std::uint32_t>(world_layout.attribute_count),
            .pVertexAttributeDescriptions = attributes.data(),
        };
        VkPipelineInputAssemblyStateCreateInfo input_assembly = {
            .sType =
                VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
            .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        };
        VkPipelineViewportStateCreateInfo viewport_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
            .viewportCount = 1,
            .scissorCount = 1,
        };
        VkPipelineRasterizationStateCreateInfo rasterization = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
            .polygonMode = VK_POLYGON_MODE_FILL,
            .cullMode = VK_CULL_MODE_BACK_BIT,
            .frontFace = VK_FRONT_FACE_CLOCKWISE,
            .lineWidth = 1.0f,
        };
        VkPipelineMultisampleStateCreateInfo multisample = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
            .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
        };
        VkPipelineDepthStencilStateCreateInfo depth_stencil = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
            .depthTestEnable = VK_TRUE,
            .depthWriteEnable = VK_TRUE,
            .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
        };
        VkPipelineColorBlendAttachmentState blend_attachment = {
            .blendEnable = VK_FALSE,
            .colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
        };
        VkPipelineColorBlendStateCreateInfo blend = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
            .attachmentCount = 1,
            .pAttachments = &blend_attachment,
        };
        const std::array<VkDynamicState, 2> dynamic_states = {
            VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo dynamic = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .dynamicStateCount =
                static_cast<std::uint32_t>(dynamic_states.size()),
            .pDynamicStates = dynamic_states.data(),
        };
        VkGraphicsPipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .stageCount = static_cast<std::uint32_t>(shader_stages.size()),
            .pStages = shader_stages.data(),
            .pVertexInputState = &vertex_input,
            .pInputAssemblyState = &input_assembly,
            .pViewportState = &viewport_state,
            .pRasterizationState = &rasterization,
            .pMultisampleState = &multisample,
            .pDepthStencilState = &depth_stencil,
            .pColorBlendState = &blend,
            .pDynamicState = &dynamic,
            .layout = pipeline_layout_,
            .renderPass = new_render_pass,
            .subpass = 2,
        };
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1, &pipeline_info, nullptr, &new_pipeline);
        vkDestroyShaderModule(device_, fragment_shader, nullptr);
        vkDestroyShaderModule(device_, vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines");
            return Status::Fatal;
        }

        VkShaderModule sampled_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule sampled_fragment_shader = VK_NULL_HANDLE;
        shader_info.codeSize = sizeof(BootstrapNoncanonicalSampledOpaqueVertexSpirv);
        shader_info.pCode = BootstrapNoncanonicalSampledOpaqueVertexSpirv;
        if (!check(vkCreateShaderModule(device_, &shader_info, nullptr, &sampled_vertex_shader),
                "vkCreateShaderModule(bootstrap noncanonical sampled opaque vertex)"))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_info.codeSize = sizeof(BootstrapNoncanonicalSampledOpaqueFragmentSpirv);
        shader_info.pCode = BootstrapNoncanonicalSampledOpaqueFragmentSpirv;
        if (!check(vkCreateShaderModule(device_, &shader_info, nullptr, &sampled_fragment_shader),
                "vkCreateShaderModule(bootstrap noncanonical sampled opaque fragment)"))
        {
            vkDestroyShaderModule(device_, sampled_vertex_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = sampled_vertex_shader;
        shader_stages[1].module = sampled_fragment_shader;
        const VkVertexInputBindingDescription sampled_binding = {
            .binding = 0,
            .stride = sampled_world_layout.stride,
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, VertexLayout::MaxAttributes> sampled_attributes = {};
        for (std::uint32_t index = 0; index < sampled_world_layout.attribute_count; ++index)
        {
          sampled_attributes[index] = {
              .location = index,
              .binding = 0,
              .format =
                  vertex_format(sampled_world_layout.attributes[index].format),
              .offset = sampled_world_layout.attributes[index].offset};
        }
        vertex_input.pVertexBindingDescriptions = &sampled_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(sampled_world_layout.attribute_count);
        vertex_input.pVertexAttributeDescriptions = sampled_attributes.data();
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1, &pipeline_info, nullptr,
            &new_sampled_opaque_pipeline);
        vkDestroyShaderModule(device_, sampled_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, sampled_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(bootstrap noncanonical sampled opaque)");
            return Status::Fatal;
        }

        depth_stencil.stencilTestEnable = VK_FALSE;
        depth_stencil.front = {};
        depth_stencil.back = {};
        blend.attachmentCount = 1;
        blend.pAttachments = &blend_attachment;
        pipeline_info.layout = shader_program_provider_ ?
            ui_pipeline_layout_ : pipeline_layout_;
        const VkFormat ui_color_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        const VkPipelineRenderingCreateInfo ui_rendering = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
            .colorAttachmentCount = 1,
            .pColorAttachmentFormats = &ui_color_format,
        };
        pipeline_info.pNext = &ui_rendering;
        pipeline_info.renderPass = VK_NULL_HANDLE;
        pipeline_info.subpass = 0;
        VkShaderModule ui_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule ui_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("stub_notransform_t",
                R5ShaderStage::Vertex, BootstrapUiVertexSpirv,
                sizeof(BootstrapUiVertexSpirv),
                "vkCreateShaderModule(R4 UI vertex)",
                ui_vertex_shader))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        if (!create_shader_module("stub_default",
                R5ShaderStage::Fragment, BootstrapUiFragmentSpirv,
                sizeof(BootstrapUiFragmentSpirv),
                "vkCreateShaderModule(R4 UI fragment)",
                ui_fragment_shader))
        {
            vkDestroyShaderModule(device_, ui_vertex_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = ui_vertex_shader;
        shader_stages[1].module = ui_fragment_shader;
        const VkVertexInputBindingDescription ui_binding = {
            .binding = 0,
            .stride = sizeof(VertexTL),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        const std::array<VkVertexInputAttributeDescription, 3> ui_attributes = {
            VkVertexInputAttributeDescription{.location = 0,
                                              .binding = 0,
                                              .format = shader_program_provider_ ?
                                                  VK_FORMAT_R32G32B32A32_SFLOAT :
                                                  VK_FORMAT_R32G32_SFLOAT,
                                              .offset = 0},
            VkVertexInputAttributeDescription{.location = 1,
                                              .binding = 0,
                                              .format = VK_FORMAT_R32G32_SFLOAT,
                                              .offset = 20},
            VkVertexInputAttributeDescription{.location = 2,
                                              .binding = 0,
                                              // bootstrap_ui.vert does not swap red
                                              // and blue, unlike the shader of the game.
                                              .format = shader_program_provider_ ?
                                                  VK_FORMAT_R8G8B8A8_UNORM :
                                                  VK_FORMAT_B8G8R8A8_UNORM,
                                              .offset = 16},
        };
        vertex_input.vertexBindingDescriptionCount = 1;
        vertex_input.pVertexBindingDescriptions = &ui_binding;
        vertex_input.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(ui_attributes.size());
        vertex_input.pVertexAttributeDescriptions = ui_attributes.data();
        rasterization.cullMode = VK_CULL_MODE_NONE;
        depth_stencil.depthTestEnable = VK_FALSE;
        depth_stencil.depthWriteEnable = VK_FALSE;
        blend_attachment.blendEnable = VK_TRUE;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        const std::array<VkDynamicState, 3> ui_dynamic_states = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
            VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY,
        };
        const VkPipelineDynamicStateCreateInfo ui_dynamic = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .dynamicStateCount =
                static_cast<std::uint32_t>(ui_dynamic_states.size()),
            .pDynamicStates = ui_dynamic_states.data(),
        };
        pipeline_info.pDynamicState = &ui_dynamic;
        for (std::size_t topology_class = 0;
             topology_class < new_ui_pipelines.size(); ++topology_class)
        {
            input_assembly.topology = vk_topology(
                detail::canonical_ui_topology(
                    static_cast<detail::UiTopologyClass>(topology_class)));
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr,
                &new_ui_pipelines[topology_class]);
            if (result != VK_SUCCESS)
                break;
        }
        vkDestroyShaderModule(device_, ui_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, ui_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(ui)");
            return Status::Fatal;
        }
        const VkSemaphoreCreateInfo semaphore_info = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        const VkFenceCreateInfo fence_info = {
            .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (std::size_t index = 0; index < new_images.size(); ++index)
        {
            if (!check(vkCreateSemaphore(device_, &semaphore_info, nullptr, &new_render_finished[index]),
                    "vkCreateSemaphore(present)") ||
                !check(vkCreateFence(device_, &fence_info, nullptr, &new_present_fences[index]),
                    "vkCreateFence(present)"))
            {
                clean_new_swapchain();
                return Status::Fatal;
            }
        }

        VkCommandBufferAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = command_pool_,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount =
                static_cast<std::uint32_t>(new_commands.size()),
        };
        result = vkAllocateCommandBuffers(device_, &allocate_info, new_commands.data());
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkAllocateCommandBuffers");
            return Status::Fatal;
        }
        new_commands_allocated = true;
    }
    catch (...)
    {
        clean_new_swapchain();
        throw;
    }

    R5FrameResources new_frame_resources(
        device_, &memory_allocator_, extent, new_images.size());
    if (!new_frame_resources.adopt_external(R5FrameResource::FinalSdr,
            format.format, new_images, std::move(new_image_views)))
    {
        clean_new_swapchain();
        return fail("create_swapchain", VK_ERROR_INITIALIZATION_FAILED,
            "Failed to adopt the R5 frame-resource candidate");
    }

    const VkResult retired_wait = wait_pending_present_fences(present_fences_, present_fence_pending_);
    if (retired_wait != VK_SUCCESS && retired_wait != VK_ERROR_DEVICE_LOST)
    {
        clean_new_swapchain();
        check(retired_wait, "vkWaitForFences(retired present)");
        return Status::Fatal;
    }
    const bool retired_device_lost = retired_wait == VK_ERROR_DEVICE_LOST;
    if (retired_device_lost)
    {
        destroy_swapchain();
        clean_new_swapchain();
        return fail("vkWaitForFences(retired present)", retired_wait,
            "Device lost while retiring the previous swapchain");
    }

    destroy_swapchain();
    swapchain_ = new_swapchain;
    new_swapchain = VK_NULL_HANDLE;
    // The device is idle here.
    if (swapchain_format_ != format.format)
        save_picture_.destroy(memory_allocator_);
    swapchain_format_ = format.format;
    swapchain_extent_ = extent;
    swapchain_transfer_source_ = transfer_source_supported;
    observed_extent_ = state.pixel_extent;
    images_ = std::move(new_images);
    frame_resources_ = std::move(new_frame_resources);
    render_pass_ = new_render_pass;
    new_render_pass = VK_NULL_HANDLE;
    // Swapchain creation is transactional above. Publish the replacement payload
    // into the same logical bootstrap slot only after every new object succeeded.
    bootstrap_world_pipeline_.pipeline = new_pipeline;
    bootstrap_world_pipeline_.render_pass = render_pass_;
    bootstrap_world_pipeline_.vertex_stride = world_layout.stride;
    bootstrap_world_pipeline_.attribute_count = static_cast<std::uint32_t>(world_layout.attribute_count);
    std::copy_n(world_layout.attributes, world_layout.attribute_count,
        bootstrap_world_pipeline_.attributes.begin());
    bootstrap_world_pipeline_.main_pass = new_main_pass;
    bootstrap_world_pipeline_.draw_kind = WorldDrawKind::PositionColor;
    bootstrap_world_pipeline_.topology = WorldTopology::TriangleList;
    bootstrap_world_pipeline_.occupied = new_pipeline != VK_NULL_HANDLE;
    new_pipeline = VK_NULL_HANDLE;
    bootstrap_sampled_opaque_pipeline_.pipeline = new_sampled_opaque_pipeline;
    bootstrap_sampled_opaque_pipeline_.render_pass = render_pass_;
    bootstrap_sampled_opaque_pipeline_.vertex_stride = sampled_world_layout.stride;
    bootstrap_sampled_opaque_pipeline_.attribute_count =
        static_cast<std::uint32_t>(sampled_world_layout.attribute_count);
    std::copy_n(sampled_world_layout.attributes, sampled_world_layout.attribute_count,
        bootstrap_sampled_opaque_pipeline_.attributes.begin());
    bootstrap_sampled_opaque_pipeline_.main_pass = new_main_pass;
    bootstrap_sampled_opaque_pipeline_.draw_kind = WorldDrawKind::SampledOpaque;
    bootstrap_sampled_opaque_pipeline_.topology = WorldTopology::TriangleList;
    bootstrap_sampled_opaque_pipeline_.occupied = new_sampled_opaque_pipeline != VK_NULL_HANDLE;
    new_sampled_opaque_pipeline = VK_NULL_HANDLE;
    const VertexLayout deferred_layout = vertex_deferred_static_lmh_layout();
    const VertexLayout flat_layout = vertex_deferred_static_layout();
    const VertexLayout lod_layout = vertex_lod_layout();
    for (std::size_t topology_class = 0;
         topology_class < new_ui_pipelines.size(); ++topology_class)
    {
        UiPipelineResource& resource = ui_pipelines_[topology_class];
        resource.pipeline = new_ui_pipelines[topology_class];
        resource.topology_class =
            static_cast<detail::UiTopologyClass>(topology_class);
        resource.occupied = resource.pipeline != VK_NULL_HANDLE;
        new_ui_pipelines[topology_class] = VK_NULL_HANDLE;
    }
    command_buffers_ = std::move(new_commands);
    image_in_flight_ = std::move(new_image_in_flight);
    vsync_ = state.vsync;
    render_finished_ = std::move(new_render_finished);
    present_fences_ = std::move(new_present_fences);
    present_fence_pending_ = std::move(new_present_fence_pending);

    emit(DiagnosticSeverity::Info, recreation ? "recreate_swapchain" : "create_swapchain", VK_SUCCESS,
        "Swapchain %ux%u, color format %d, images %u, present mode %d, screenshots %s",
        extent.width, extent.height, static_cast<int>(swapchain_format_),
        static_cast<unsigned>(images_.size()), static_cast<int>(present_mode),
        swapchain_transfer_source_ ? "supported" : "unsupported");
    return Status::Success;
}

Status VulkanCore::initialize(const FrameWindowState& state) noexcept
{
    shutdown();
    if (device_ != VK_NULL_HANDLE || instance_ != VK_NULL_HANDLE)
        return Status::Fatal;
    // Every initialization is a new resource epoch. Owner-qualified logical
    // handles from an earlier device lifetime must never alias new slot 0/generation 1 resources.
    resource_owner_ = allocate_resource_owner();
    fatal_ = false;
    failure_ = VK_SUCCESS;
    surface_recovery_ = {};
    sampled_image_allocation_exhausted_ = false;
    texture_memory_reported_ = false;
    shutdown_failed_ = false;
    validation_failed_.store(false, std::memory_order_relaxed);
    render_graph_execution_reported_ = false;
    graph_only_execution_reported_ = false;
    gameplay_omission_reported_ = false;
    upload_device_lost_.store(false, std::memory_order_relaxed);
    frame_window_state_ = state;

    try
    {
#if defined(_WIN32)
        if (validation_requested_ && !force_validation_layer_environment())
        {
            fail("Vulkan validation", VK_ERROR_INITIALIZATION_FAILED,
                "Failed to force VK_LAYER_KHRONOS_validation");
            shutdown();
            return Status::Fatal;
        }
#endif
        PFN_vkGetInstanceProcAddr const get_instance_proc_addr =
            surface_provider_.get_instance_proc_addr();
        if (!get_instance_proc_addr)
        {
            fail("get_instance_proc_addr", VK_ERROR_INITIALIZATION_FAILED,
                surface_provider_.error_string());
            shutdown();
            return Status::Fatal;
        }
        volkInitializeCustom(get_instance_proc_addr);
        if (!create_instance())
        {
            shutdown();
            return Status::Fatal;
        }
        if (!surface_provider_.create_surface(instance_, surface_))
        {
            fail("create_surface", VK_ERROR_SURFACE_LOST_KHR, surface_provider_.error_string());
            shutdown();
            return Status::Fatal;
        }
        if (surface_ == VK_NULL_HANDLE)
        {
            fail("create_surface", VK_ERROR_SURFACE_LOST_KHR, "Surface provider returned a null surface");
            shutdown();
            return Status::Fatal;
        }
        if (!select_physical_device() || !create_device() || !create_descriptor_resources() ||
            !create_pipeline_layout())
        {
            shutdown();
            return Status::Fatal;
        }

        const Status swapchain_status = create_swapchain(state, false);
        if (is_fatal(swapchain_status) || !create_sync_objects() ||
            !create_sampled_image_streaming_resources() ||
            validation_failed_.load(std::memory_order_relaxed))
        {
            if (validation_failed_.load(std::memory_order_relaxed) && !fatal_)
                fail("Vulkan validation", VK_ERROR_VALIDATION_FAILED_EXT, "Validation error during initialization");
            shutdown();
            return Status::Fatal;
        }

        initialized_ = true;
        emit(DiagnosticSeverity::Info, "initialize", VK_SUCCESS,
            "XRAY_R5_V1 indexed-draw core initialized");
        return swapchain_status == Status::Skipped ? Status::Skipped : Status::Success;
    }
    catch (const std::bad_alloc&)
    {
        fail("initialize", VK_ERROR_OUT_OF_HOST_MEMORY, "Host memory allocation failed");
    }
    catch (...)
    {
        fail("initialize", VK_ERROR_UNKNOWN, "Unexpected exception during Vulkan initialization");
    }

    shutdown();
    return Status::Fatal;
}

Status VulkanCore::recreate_swapchain_impl(const FrameWindowState& state, bool surface_lost)
{
    if (!initialized_ || device_ == VK_NULL_HANDLE)
        return fail("recreate_swapchain", VK_ERROR_INITIALIZATION_FAILED, "Vulkan core is not initialized");
    if (frame_acquired_)
        return fail("recreate_swapchain", VK_ERROR_INITIALIZATION_FAILED,
            "Cannot recreate a swapchain while a frame is acquired");
    if (detail::surface_suspended(state))
        return Status::Skipped;
    if (screenshot_requested_)
        fail_screenshot("swapchain was recreated before screenshot capture");
    const VkResult idle_result = wait_device_idle();
    if (idle_result != VK_SUCCESS)
    {
        if (idle_result == VK_ERROR_DEVICE_LOST)
        {
            wait_pending_present_fences(present_fences_, present_fence_pending_);
            destroy_swapchain();
        }
        return fail("vkDeviceWaitIdle(recreate_swapchain)", idle_result,
            "Vulkan device wait failed during swapchain recreation");
    }

    if (surface_lost)
        failure_ = VK_ERROR_SURFACE_LOST_KHR;
    else if (!surface_recovery_)
    {
        const Status result = create_swapchain(state, true);
        if (!is_fatal(result))
            return result == Status::Success ? Status::SwapchainRecreated : result;
    }
    return recover_surface(state);
}

Status VulkanCore::recover_surface(const FrameWindowState& state)
{
    using namespace std::chrono_literals;
    const auto unrecoverable = [this]
    {
        return failure_ == VK_ERROR_DEVICE_LOST || validation_failed_.load(std::memory_order_relaxed);
    };
    if (unrecoverable())
        return Status::Fatal;

    const auto now = std::chrono::steady_clock::now();
    if (!surface_recovery_)
    {
        emit(DiagnosticSeverity::Warning, "recover_surface", failure_,
            "The window surface or its swapchain was lost; making both again");
        surface_recovery_ = {.deadline = now + 5s, .next_attempt = now};
    }
    fatal_ = false;
    if (now < surface_recovery_->next_attempt)
        return Status::Skipped;
    surface_recovery_->next_attempt = now + 250ms;

    // The caller has waited for the device, but not for the presentation.
    if (wait_pending_present_fences(present_fences_, present_fence_pending_) == VK_ERROR_DEVICE_LOST)
        return fail("vkWaitForFences(lost surface)", VK_ERROR_DEVICE_LOST, "Device lost with its surface");
    destroy_swapchain();
    if (surface_ != VK_NULL_HANDLE)
        surface_provider_.destroy_surface(instance_, surface_);
    surface_ = VK_NULL_HANDLE;

    VkBool32 supported = VK_FALSE;
    if (!surface_provider_.create_surface(instance_, surface_) || surface_ == VK_NULL_HANDLE)
    {
        surface_ = VK_NULL_HANDLE;
        fail("create_surface", VK_ERROR_SURFACE_LOST_KHR, surface_provider_.error_string());
    }
    else if (check(vkGetPhysicalDeviceSurfaceSupportKHR(physical_device_, present_family_, surface_, &supported),
                 "vkGetPhysicalDeviceSurfaceSupportKHR"))
    {
        const Status result = supported ? create_swapchain(state, true) :
            fail("recover_surface", VK_ERROR_SURFACE_LOST_KHR, "The device cannot present to the new surface");
        if (!is_fatal(result))
        {
            surface_recovery_.reset();
            return result == Status::Success ? Status::SwapchainRecreated : result;
        }
    }
    if (unrecoverable())
        return Status::Fatal;
    if (now >= surface_recovery_->deadline)
        return fail("recover_surface", failure_, "The window surface did not come back");
    fatal_ = false;
    return Status::Skipped;
}

Status VulkanCore::recreate_swapchain(const FrameWindowState& state) noexcept
{
    if (fatal_ || validation_failed_.load(std::memory_order_relaxed))
        return fail("recreate_swapchain", validation_failed_.load(std::memory_order_relaxed) ?
            VK_ERROR_VALIDATION_FAILED_EXT : VK_ERROR_UNKNOWN, "Vulkan core is in a fatal state");

    try
    {
        frame_window_state_ = state;
        return recreate_swapchain_impl(state);
    }
    catch (const std::bad_alloc&)
    {
        return fail("recreate_swapchain", VK_ERROR_OUT_OF_HOST_MEMORY, "Host memory allocation failed");
    }
    catch (...)
    {
        return fail("recreate_swapchain", VK_ERROR_UNKNOWN, "Unexpected exception during swapchain recreation");
    }
}

bool VulkanCore::render_graph_matches_swapchain() const noexcept
{
    const R5RenderGraphVulkanLayoutGeneration* active =
        render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
    return !active ||
        (active->extent.width == swapchain_extent_.width &&
            active->extent.height == swapchain_extent_.height &&
            active->external_present_format == swapchain_format_);
}

Status VulkanCore::begin_frame_impl(const FrameWindowState& state)
{
    if (!initialized_)
        return fail("begin_frame", VK_ERROR_INITIALIZATION_FAILED, "Vulkan core is not initialized");
    if (fatal_)
        return Status::Fatal;
    if (validation_failed_.load(std::memory_order_relaxed))
        return fail("begin_frame", VK_ERROR_VALIDATION_FAILED_EXT, "Vulkan validation reported an error");
    if (frame_acquired_)
        return fail("begin_frame", VK_ERROR_INITIALIZATION_FAILED, "Previous frame was not ended");
    if (detail::surface_suspended(state))
        return Status::Skipped;

    if (swapchain_ == VK_NULL_HANDLE || state.pixel_extent.width != observed_extent_.width ||
        state.pixel_extent.height != observed_extent_.height)
    {
        const Status recreation = recreate_swapchain_impl(state);
        if (is_fatal(recreation) || recreation == Status::Skipped)
            return recreation;
        if (swapchain_ == VK_NULL_HANDLE)
            return Status::Skipped;
    }
    if (!render_graph_matches_swapchain())
        return Status::SwapchainRecreated;

    FrameSync& frame = frames_[frame_index_];
    auto profile_begin = std::chrono::steady_clock::now();
    if (!check(vkWaitForFences(device_, 1, &frame.in_flight, VK_TRUE,
            std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences(frame)"))
        return Status::Fatal;
    const auto frame_fence_end = std::chrono::steady_clock::now();
    const double frame_fence_ms = std::chrono::duration<double, std::milli>(
        frame_fence_end - profile_begin).count();
    profiler::add_zone(frame_profile_stage_name(FrameProfileStage::FrameFenceWait),
        profile_begin, frame_fence_end);
    save_picture_.frame_finished(frame_index_);
    sun_wanted_ = true;
    for (const CapturedImage& views : sun_views_[frame_index_].take(memory_allocator_))
    {
        R5GpuSunViewState state;
        std::memcpy(&state, views.bytes.data(), sizeof(state));
        sun_wanted_ = state.sees_sky != 0 || state.wanted != 0;
    }
    collect_frame_profile(frame_index_);
    set_frame_profile_cpu(FrameProfileStage::FrameFenceWait, frame_fence_ms);
    canonical_geometry_arena_.begin_frame(frame_index_);
    if (!collect_retired_geometry())
        return Status::Fatal;
    if (render_graph_layouts_)
    {
        std::string diagnostics;
        if (!render_graph_layouts_->notify_frame_fence_completed(
                frame_index_, diagnostics))
        {
            return fail("render graph frame-fence completion",
                VK_ERROR_INITIALIZATION_FAILED, diagnostics.c_str());
        }
    }
    reset_dynamic_upload(frame_index_);
    if (!process_sampled_image_streaming())
        return fail("R5 sampled-image streaming", VK_ERROR_UNKNOWN,
            "Sampled-image upload or publication failed");

    profile_begin = std::chrono::steady_clock::now();
    const VkResult acquire = vkAcquireNextImageKHR(device_, swapchain_,
        std::numeric_limits<std::uint64_t>::max(), frame.image_available, VK_NULL_HANDLE, &image_index_);
    set_frame_profile_cpu(FrameProfileStage::AcquireImage,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    const detail::ResultClass acquire_class = detail::classify_acquire_result(acquire);
    if (acquire_class == detail::ResultClass::Fatal)
    {
        char message[96] = {};
        std::snprintf(message, sizeof(message), "Unexpected acquire result (%d)", static_cast<int>(acquire));
        return fail("vkAcquireNextImageKHR", acquire, message);
    }
    if (acquire == VK_ERROR_OUT_OF_DATE_KHR || acquire == VK_ERROR_SURFACE_LOST_KHR)
        return recreate_swapchain_impl(state, acquire == VK_ERROR_SURFACE_LOST_KHR);

    recreate_after_present_ = acquire == VK_SUBOPTIMAL_KHR;
    if (image_index_ >= command_buffers_.size() || image_index_ >= images_.size() ||
        image_index_ >= image_in_flight_.size() ||
        image_index_ >= render_finished_.size() || image_index_ >= present_fences_.size() ||
        image_index_ >= present_fence_pending_.size())
    {
        return fail("vkAcquireNextImageKHR", VK_ERROR_INITIALIZATION_FAILED,
            "Acquired image index is outside swapchain storage");
    }

    VkFence& present_fence = present_fences_[image_index_];
    profile_begin = std::chrono::steady_clock::now();
    if (present_fence_pending_[image_index_])
    {
        if (!check(vkWaitForFences(device_, 1, &present_fence, VK_TRUE,
                std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences(present reuse)"))
            return Status::Fatal;
        if (!check(vkResetFences(device_, 1, &present_fence), "vkResetFences(present reuse)"))
            return Status::Fatal;
        present_fence_pending_[image_index_] = false;
    }
    set_frame_profile_cpu(FrameProfileStage::PresentFenceWait,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());

    const VkFence image_fence = image_in_flight_[image_index_];
    profile_begin = std::chrono::steady_clock::now();
    if (image_fence != VK_NULL_HANDLE && image_fence != frame.in_flight)
    {
        if (!check(vkWaitForFences(device_, 1, &image_fence, VK_TRUE,
                std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences(image)"))
            return Status::Fatal;
    }
    set_frame_profile_cpu(FrameProfileStage::ImageFenceWait,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());

    profile_begin = std::chrono::steady_clock::now();
    const VkCommandBuffer command = command_buffers_[image_index_];
    if (!check(vkResetCommandBuffer(command, 0), "vkResetCommandBuffer"))
        return Status::Fatal;

    VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!check(vkBeginCommandBuffer(command, &begin_info), "vkBeginCommandBuffer"))
        return Status::Fatal;
    set_frame_profile_cpu(FrameProfileStage::CommandBufferBegin,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());

    if (validation_failed_.load(std::memory_order_relaxed))
        return fail("begin_frame", VK_ERROR_VALIDATION_FAILED_EXT, "Vulkan validation reported an error");

    frame_acquired_ = true;
    frame_aborted_ = false;
    gameplay_published_ = false;
    return Status::Success;
}

Status VulkanCore::begin_frame(const FrameWindowState& state) noexcept
{
    XRAY_PROFILER_ZONE("R5 begin frame");
    try
    {
        frame_window_state_ = state;
        return begin_frame_impl(state);
    }
    catch (const std::bad_alloc&)
    {
        return fail("begin_frame", VK_ERROR_OUT_OF_HOST_MEMORY, "Host memory allocation failed");
    }
    catch (...)
    {
        return fail("begin_frame", VK_ERROR_UNKNOWN, "Unexpected exception while beginning a frame");
    }
}

// The files of the game have 16-bit indices, but some code widens them.
static bool narrow_indices(
    std::span<const std::uint32_t> indices, std::vector<std::uint16_t>& narrowed)
{
    if (std::ranges::any_of(indices, [](std::uint32_t index) { return index > 0xffffU; }))
        return false;
    narrowed.assign(indices.begin(), indices.end());
    return true;
}

MeshHandle VulkanCore::create_static_mesh(const StaticMeshData& mesh) noexcept
{
    if (!initialized_ || device_ == VK_NULL_HANDLE || fatal_ || frame_acquired_ ||
        validation_failed_.load(std::memory_order_relaxed) || !valid(validate_static_mesh(mesh)))
    {
        emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_INITIALIZATION_FAILED,
            "R5 static mesh data or Vulkan core state is invalid");
        return {};
    }
    // Makes room for a new level before its first frame.
    if (!collect_retired_geometry())
        return {};

    MeshResource resource;
    // No frame has seen the addresses yet, so they need no retirement.
    const auto cleanup = [&]() noexcept
    { canonical_geometry_arena_.release(resource.canonical_addresses); };

    try
    {
        if (mesh.vertex_bytes.size > std::numeric_limits<VkDeviceSize>::max() ||
            mesh.index_bytes.size > std::numeric_limits<VkDeviceSize>::max())
        {
            emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_OUT_OF_DEVICE_MEMORY,
                "R5 static mesh payload exceeds Vulkan device-size limits");
            return {};
        }

        resource.vertex_stride = mesh.vertex_layout.stride;
        resource.attribute_count = static_cast<std::uint32_t>(mesh.vertex_layout.attribute_count);
        std::copy_n(mesh.vertex_layout.attributes, mesh.vertex_layout.attribute_count, resource.attributes.begin());
        resource.index_format = mesh.index_format;
        resource.vertex_count = static_cast<std::uint32_t>(mesh.vertex_count);
        resource.index_count = static_cast<std::uint32_t>(mesh.index_count);
        std::uint32_t shared_indices = R5NoIndices;
        if (valid_handle_value(mesh.index_owner))
        {
            const std::size_t index_size = index_format_size(mesh.index_format);
            const MeshResource* owner = mesh.index_owner.owner == resource_owner_ &&
                    mesh.index_owner.slot < meshes_.size() ?
                &meshes_[mesh.index_owner.slot] : nullptr;
            if (!owner || !owner->occupied || owner->generation != mesh.index_owner.generation ||
                owner->index_format != mesh.index_format ||
                mesh.index_owner_first > owner->index_count ||
                mesh.index_count > owner->index_count - mesh.index_owner_first ||
                std::memcmp(owner->index_bytes.data() + mesh.index_owner_first * index_size,
                    mesh.index_bytes.data, mesh.index_bytes.size) != 0)
            {
                emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_INITIALIZATION_FAILED,
                    "The index owner of an R5 static mesh does not have its indices");
                return {};
            }
            resource.index_storage = owner->index_storage;
            resource.index_bytes = owner->index_bytes.subspan(
                mesh.index_owner_first * index_size, mesh.index_bytes.size);
            if (owner->canonical_addresses.vertices != 0)
                shared_indices = owner->canonical_addresses.first_index + mesh.index_owner_first;
        }
        else
        {
            resource.index_storage = std::make_shared<const std::vector<std::byte>>(
                mesh.index_bytes.data, mesh.index_bytes.data + mesh.index_bytes.size);
            resource.index_bytes = *resource.index_storage;
        }
        if (!mesh.validation_only)
        {
            std::vector<std::byte> canonical_vertices;
            canonical_vertices.resize(
                resource.vertex_count * sizeof(R5CanonicalVertex));
            bool canonical_vertices_valid = true;
            for (std::uint32_t vertex = 0; vertex != resource.vertex_count;
                 ++vertex)
            {
                R5CanonicalVertex canonical;
                const std::byte* source = mesh.vertex_bytes.data +
                    static_cast<std::size_t>(vertex) * resource.vertex_stride;
                if (!canonicalize_r5_gameplay_vertex(
                        mesh.vertex_layout, source, canonical))
                {
                    canonical_vertices_valid = false;
                    break;
                }
                std::memcpy(canonical_vertices.data() +
                        static_cast<std::size_t>(vertex) * sizeof(canonical),
                    &canonical, sizeof(canonical));
            }
            if (!canonical_vertices_valid)
                canonical_vertices.clear();
            // None if another mesh has them already.
            std::span<const std::uint16_t> indices;
            std::vector<std::uint16_t> narrowed;
            if (shared_indices == R5NoIndices && resource.index_format == IndexFormat::Uint16)
            {
                indices = {reinterpret_cast<const std::uint16_t*>(resource.index_bytes.data()),
                    resource.index_count};
            }
            else if (shared_indices == R5NoIndices)
            {
                if (!narrow_indices({reinterpret_cast<const std::uint32_t*>(
                        resource.index_bytes.data()), resource.index_count}, narrowed))
                {
                    emit(DiagnosticSeverity::Error, "create_static_mesh",
                        VK_ERROR_INITIALIZATION_FAILED,
                        "The mesh has more vertices than 16-bit indices can reach");
                    return {};
                }
                indices = narrowed;
            }
            if (!canonical_vertices.empty())
            {
                std::string arena_diagnostics;
                if (!canonical_geometry_arena_.stage(canonical_vertices, indices,
                        resource.canonical_addresses, arena_diagnostics, shared_indices))
                {
                    cleanup();
                    emit(DiagnosticSeverity::Error, "canonical geometry arena",
                        VK_ERROR_OUT_OF_DEVICE_MEMORY, "%s",
                        arena_diagnostics.c_str());
                    return {};
                }
            }
        }

        const MeshHandle handle = publish_mesh(std::move(resource), "create_static_mesh");
        if (!valid_handle_value(handle))
            cleanup();
        return handle;
    }
    catch (const std::bad_alloc&)
    {
        cleanup();
        emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_OUT_OF_HOST_MEMORY,
            "Host memory allocation failed");
        return {};
    }
    catch (...)
    {
        cleanup();
        emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_UNKNOWN,
            "Unexpected exception while creating a static mesh");
        return {};
    }
}

// Leaves the resource unchanged when it fails.
MeshHandle VulkanCore::publish_mesh(MeshResource&& resource, const char* operation)
{
    for (std::uint32_t slot = 0; slot < meshes_.size(); ++slot)
    {
        if (meshes_[slot].occupied)
            continue;
        resource.generation =
            meshes_[slot].generation == 0 ? 1 : meshes_[slot].generation;
        meshes_[slot] = std::move(resource);
        meshes_[slot].occupied = true;
        return { resource_owner_, slot, meshes_[slot].generation };
    }
    const std::size_t slot = meshes_.size();
    if (slot >= MeshHandle::InvalidSlot)
    {
        emit(DiagnosticSeverity::Error, operation, VK_ERROR_TOO_MANY_OBJECTS,
            "R5 mesh handle storage is exhausted");
        return {};
    }
    if (slot < retired_mesh_generations_.size())
        resource.generation = retired_mesh_generations_[slot] == 0 ? 1 : retired_mesh_generations_[slot];
    meshes_.push_back(std::move(resource));
    meshes_.back().occupied = true;
    return { resource_owner_, static_cast<std::uint32_t>(slot), meshes_.back().generation };
}

MeshHandle VulkanCore::create_skinned_mesh(std::span<const R5GpuSkinnedVertex> vertices,
    std::span<const std::uint32_t> indices) noexcept
{
    constexpr std::size_t limit = std::numeric_limits<std::uint32_t>::max();
    const bool usable = initialized_ && device_ != VK_NULL_HANDLE && !fatal_ &&
        !validation_failed_.load(std::memory_order_relaxed) && !vertices.empty() &&
        !indices.empty() && vertices.size() <= limit && indices.size() <= limit &&
        std::ranges::all_of(indices, [&](std::uint32_t index) { return index < vertices.size(); });
    MeshResource resource;
    std::string diagnostics = "R5 skinned mesh data or Vulkan core state is invalid";
    try
    {
        std::vector<std::uint16_t> narrowed;
        if (usable && narrow_indices(indices, narrowed) &&
            canonical_geometry_arena_.stage(std::as_bytes(vertices), narrowed,
                resource.canonical_addresses, diagnostics))
        {
            resource.vertex_stride = sizeof(R5GpuSkinnedVertex);
            resource.vertex_count = static_cast<std::uint32_t>(vertices.size());
            resource.index_count = static_cast<std::uint32_t>(indices.size());
            for (const R5GpuSkinnedVertex& vertex : vertices)
            {
                for (const std::uint8_t bone : vertex.bones)
                    resource.bone_count = std::max(resource.bone_count, bone + 1U);
            }
            const MeshHandle handle = publish_mesh(std::move(resource), "create_skinned_mesh");
            if (valid_handle_value(handle))
                return handle;
            diagnostics = "R5 skinned mesh was not published";
        }
    }
    catch (...)
    {
        diagnostics = "Unexpected exception while creating a skinned mesh";
    }
    canonical_geometry_arena_.cancel_pending(resource.canonical_addresses);
    canonical_geometry_arena_.release(resource.canonical_addresses);
    emit(DiagnosticSeverity::Error, "create_skinned_mesh", VK_ERROR_INITIALIZATION_FAILED, "%s",
        diagnostics.c_str());
    return {};
}

bool VulkanCore::destroy_mesh(MeshHandle handle) noexcept
{
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ || handle.slot >= meshes_.size())
        return false;
    MeshResource& mesh = meshes_[handle.slot];
    if (!mesh.occupied || mesh.generation != handle.generation)
        return false;
    if (frame_acquired_)
    {
        emit(DiagnosticSeverity::Error, "destroy_mesh", VK_ERROR_INITIALIZATION_FAILED,
            "Cannot destroy an R5 mesh while a frame is being recorded");
        return false;
    }
    if (device_ == VK_NULL_HANDLE)
        return false;
    try
    {
        std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
        retired_geometry_.push_back({mesh.canonical_addresses, last_graphics_timeline_value_});
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "destroy_mesh", VK_ERROR_OUT_OF_HOST_MEMORY,
            "Could not reserve deferred mesh retirement state");
        return false;
    }
    R5CanonicalGeometryArenaAddresses unused = mesh.canonical_addresses;
    if (mesh.index_storage.use_count() > 1 &&
        std::ranges::any_of(meshes_, [&mesh](const MeshResource& other) {
            return &other != &mesh && other.index_storage == mesh.index_storage &&
                other.canonical_addresses.vertices != 0; }))
        unused.first_index = R5NoIndices;
    canonical_geometry_arena_.cancel_pending(unused);
    mesh = {};
    mesh.generation = handle.generation + 1 == 0 ? 1 : handle.generation + 1;
    return true;
}

bool VulkanCore::validate_geometry_slice(MeshHandle handle, const GeometrySlice& slice) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(handle) || handle.owner != resource_owner_ || handle.slot >= meshes_.size())
        return false;
    const MeshResource& mesh = meshes_[handle.slot];
    return mesh.occupied && mesh.generation == handle.generation &&
        valid(xray::render::r5::validate_geometry_slice(slice, mesh.vertex_count, mesh.index_count,
            mesh.index_format, mesh.index_bytes.data()));
}

WorldPipelineHandle VulkanCore::bootstrap_world_pipeline() const noexcept
{
    if (!bootstrap_world_pipeline_.occupied ||
        bootstrap_world_pipeline_.pipeline == VK_NULL_HANDLE ||
        bootstrap_world_pipeline_.render_pass == VK_NULL_HANDLE)
        return {};
    return { resource_owner_, 0, bootstrap_world_pipeline_.generation };
}

WorldPipelineHandle VulkanCore::bootstrap_sampled_opaque_pipeline() const noexcept
{
    if (!bootstrap_sampled_opaque_pipeline_.occupied ||
        bootstrap_sampled_opaque_pipeline_.pipeline == VK_NULL_HANDLE ||
        bootstrap_sampled_opaque_pipeline_.render_pass == VK_NULL_HANDLE)
        return {};
    return { resource_owner_, 1, bootstrap_sampled_opaque_pipeline_.generation };
}

bool VulkanCore::world_pipeline_compatibility(WorldPipelineHandle handle,
    WorldPipelineCompatibility& compatibility) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(handle) || handle.owner != resource_owner_ || handle.slot > 1)
        return false;
    const WorldPipelineResource& resource = handle.slot == 0 ?
        bootstrap_world_pipeline_ : bootstrap_sampled_opaque_pipeline_;
    if (!resource.occupied || resource.generation != handle.generation ||
        resource.pipeline == VK_NULL_HANDLE ||
        resource.render_pass == VK_NULL_HANDLE ||
        resource.render_pass != render_pass_)
      return false;
    compatibility.handle = handle;
    compatibility.vertex_layout = { resource.vertex_stride,
        resource.attributes.data(), resource.attribute_count };
    compatibility.main_pass = resource.main_pass;
    compatibility.draw_kind = resource.draw_kind;
    compatibility.topology = resource.topology;
    return valid(validate_world_pipeline_compatibility(compatibility));
}

MainPassCompatibility VulkanCore::main_pass_compatibility() const noexcept
{
    if (bootstrap_world_pipeline_.render_pass == render_pass_ &&
        bootstrap_sampled_opaque_pipeline_.render_pass == render_pass_ &&
        bootstrap_sampled_opaque_pipeline_.main_pass == bootstrap_world_pipeline_.main_pass &&
        valid(validate_main_pass_compatibility(bootstrap_world_pipeline_.main_pass)))
        return bootstrap_world_pipeline_.main_pass;
    return {};
}

bool VulkanCore::validate_indexed_draw(const IndexedDraw& draw) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(draw.mesh) || !valid_handle_value(draw.pipeline) ||
        draw.mesh.owner != resource_owner_ || draw.pipeline.owner != resource_owner_ ||
        draw.mesh.slot >= meshes_.size() || draw.pipeline.slot > 1 ||
        !valid(validate_world_material_contract(draw.draw_kind, draw.topology, draw.material)))
        return false;

    const MeshResource& mesh = meshes_[draw.mesh.slot];
    const WorldPipelineResource& pipeline = draw.pipeline.slot == 0 ?
        bootstrap_world_pipeline_ : bootstrap_sampled_opaque_pipeline_;
    if (!mesh.occupied || mesh.generation != draw.mesh.generation ||
        pipeline.generation != draw.pipeline.generation || !pipeline.occupied ||
        pipeline.pipeline == VK_NULL_HANDLE ||
        pipeline.render_pass == VK_NULL_HANDLE ||
        pipeline.render_pass != render_pass_ ||
        pipeline.main_pass != main_pass_compatibility() ||
        pipeline.draw_kind != draw.draw_kind ||
        pipeline.topology != draw.topology)
      return false;

    if (draw.draw_kind == WorldDrawKind::SampledOpaque)
    {
        if (!valid_handle_value(draw.material) || draw.material.owner != resource_owner_ ||
            draw.material.slot >= sampled_opaque_materials_.size())
            return false;
        const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[draw.material.slot];
        if (!material.occupied ||
            material.generation != draw.material.generation ||
            material.retain_count == 0 ||
            material.descriptor_set == VK_NULL_HANDLE ||
            !valid_handle_value(material.texture) ||
            material.texture.owner != resource_owner_ ||
            material.texture.slot >= textures_.size())
          return false;
        const TextureResource& texture = textures_[material.texture.slot];
        if (!texture.occupied ||
            texture.generation != material.texture.generation ||
            texture.image == VK_NULL_HANDLE || texture.view == VK_NULL_HANDLE ||
            texture.descriptor_set != material.descriptor_set ||
            texture.material_ref_count == 0 || texture.info.width == 0 ||
            texture.info.height == 0 || texture.info.mip_levels == 0 ||
            texture.info.array_layers != 1 || texture.info.cube)
          return false;
    }
    else if (draw.pipeline.slot != 0)
        return false;

    const VertexLayout mesh_layout = { mesh.vertex_stride, mesh.attributes.data(), mesh.attribute_count };
    const VertexLayout pipeline_layout = { pipeline.vertex_stride, pipeline.attributes.data(), pipeline.attribute_count };
    const VertexLayout expected_layout = draw.draw_kind == WorldDrawKind::PositionColor ?
        vertex_position_color_layout() : vertex_position_texcoord_layout();
    if (!complete_layout_equal(mesh_layout, expected_layout) ||
        !complete_layout_equal(pipeline_layout, expected_layout) ||
        !valid(xray::render::r5::validate_indexed_draw(draw, mesh.vertex_count, mesh.index_count)))
        return false;

    const std::uint32_t index_size = index_format_size(mesh.index_format);
    if (index_size == 0 || mesh.index_bytes.size() != static_cast<std::size_t>(mesh.index_count) * index_size)
        return false;
    const std::uint32_t end = draw.first_index + draw.index_count;
    for (std::uint32_t index = draw.first_index; index < end; ++index)
    {
        std::uint32_t value = 0;
        const std::byte* source = mesh.index_bytes.data() + static_cast<std::size_t>(index) * index_size;
        if (mesh.index_format == IndexFormat::Uint16)
        {
            std::uint16_t narrow = 0;
            std::memcpy(&narrow, source, sizeof(narrow));
            value = narrow;
        }
        else if (mesh.index_format == IndexFormat::Uint32)
            std::memcpy(&value, source, sizeof(value));
        else
            return false;
        const std::int64_t vertex = static_cast<std::int64_t>(value) + draw.vertex_offset;
        if (vertex < 0 || vertex >= mesh.vertex_count)
            return false;
    }
    return true;
}

bool VulkanCore::record_indexed_draw(const IndexedDraw&) noexcept
{
    // The render graph records every draw. Only the Linux tracer still calls this.
    return frame_acquired_;
}

bool VulkanCore::ensure_gameplay_upload_capacity(
    GameplayUploadFrame& upload, VkDeviceSize capacity,
    std::string& diagnostics)
{
    if (upload.buffer != VK_NULL_HANDLE && upload.capacity >= capacity)
        return true;
    constexpr VkDeviceSize initial_capacity = 4U * 1024U * 1024U;
    constexpr VkDeviceSize minimum_growth = 4U * 1024U * 1024U;
    const VkDeviceSize growth = upload.capacity == 0 ? initial_capacity :
        std::max(upload.capacity / 4U, minimum_growth);
    const VkDeviceSize grown = std::max(capacity,
        upload.capacity > std::numeric_limits<VkDeviceSize>::max() - growth ?
            capacity : upload.capacity + growth);
    VkBuffer buffer = VK_NULL_HANDLE;
    R5VulkanAllocation memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    const VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = grown,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
            VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkResult result = vkCreateBuffer(device_, &buffer_info, nullptr, &buffer);
    VkMemoryPropertyFlags properties = 0;
    if (result != VK_SUCCESS)
    {
        if (buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, buffer, nullptr);
        diagnostics = "Gameplay scene upload buffer creation failed with VkResult " +
            std::to_string(static_cast<int>(result));
        return false;
    }
    result = memory_allocator_.allocate_for_buffer(buffer,
        R5VulkanMemoryUsage::Upload, "gameplay scene upload", memory);
    if (result == VK_SUCCESS)
        result = memory_allocator_.map(memory, &mapped);
    if (result == VK_SUCCESS)
        properties = memory.properties;
    if (result != VK_SUCCESS)
    {
        if (buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, buffer, nullptr);
        if (memory != VK_NULL_HANDLE)
            memory_allocator_.free(memory);
        diagnostics = "Gameplay scene upload buffer creation failed with VkResult " +
            std::to_string(static_cast<int>(result));
        return false;
    }
    if (upload.mapped)
        memory_allocator_.unmap(upload.memory);
    if (upload.buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device_, upload.buffer, nullptr);
    if (upload.memory != VK_NULL_HANDLE)
        memory_allocator_.free(upload.memory);
    upload.buffer = buffer;
    upload.memory = memory;
    upload.mapped = mapped;
    upload.capacity = grown;
    const VkBufferDeviceAddressInfo address = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = buffer};
    upload.address = vkGetBufferDeviceAddress(device_, &address);
    upload.static_revision = 0;
    return true;
}

void VulkanCore::omit_unusable_gameplay_resources()
{
    const auto mesh_usable = [this](std::uint32_t slot)
    {
        return slot < meshes_.size() && meshes_[slot].occupied &&
            meshes_[slot].canonical_addresses.vertices != 0;
    };
    const auto texture_usable = [this](TextureHandle handle)
    {
        return valid_handle_value(handle) && handle.owner == resource_owner_ &&
            handle.slot < textures_.size() && textures_[handle.slot].occupied &&
            textures_[handle.slot].generation == handle.generation &&
            textures_[handle.slot].view != VK_NULL_HANDLE;
    };
    const auto material_usable = [&](std::uint32_t slot)
    {
        if (slot > R5GpuDrawMaxIndex || slot >= sampled_opaque_materials_.size() ||
            !sampled_opaque_materials_[slot].occupied)
        {
            return false;
        }
        const SampledOpaqueMaterialResource& material =
            sampled_opaque_materials_[slot];
        // Cached materials passed this check, and hold references to their textures.
        if (gameplay_static_cache_.valid &&
            slot < gameplay_static_cache_.material_generations.size() &&
            gameplay_static_cache_.material_generations[slot] ==
                material.generation)
        {
            return true;
        }
        return texture_usable(material.texture) &&
            (!valid_handle_value(material.lightmap) ||
                texture_usable(material.lightmap)) &&
            std::ranges::all_of(material.surface_textures.handles,
                [&](TextureHandle handle) {
                    return texture_usable(handle) ||
                        (!valid_handle_value(handle) &&
                            material.recipe != R4MaterialRecipe::Terrain);
                });
    };
    std::size_t batches = 0;
    const auto skin_usable = [&](const R5SceneDraw& draw)
    {
        const MeshResource& mesh = meshes_[draw.geometry_index];
        const std::uint32_t palette =
            gameplay_scene_.instances[draw.instance_index].skin_palette_offset;
        if (mesh.bone_count == 0 || palette == R5GameplayInvalidIndex)
            return mesh.bone_count == 0 && palette == R5GameplayInvalidIndex;
        const std::size_t bones = gameplay_scene_.skins.size();
        batches += (mesh.vertex_count + R5SkinBatchVertices - 1) / R5SkinBatchVertices;
        return palette <= bones && mesh.bone_count <= bones - palette &&
            batches <= R5MaxSkinBatches;
    };
    std::uint32_t omitted = omit_unusable_r5_gameplay_draws(gameplay_scene_,
        [&](const R5SceneDraw& draw)
        {
            const bool geometry_usable =
                (draw.flags & R5GameplayDrawDynamicGeometry) != 0 ?
                draw.geometry_index < gameplay_scene_.dynamic_geometries.size() :
                mesh_usable(draw.geometry_index) && skin_usable(draw);
            return geometry_usable && draw.instance_index <= R5GpuDrawMaxIndex &&
                material_usable(draw.material_index);
        });
    std::size_t blade_count = 0;
    for (R5SceneGrassBatch& batch : gameplay_scene_.grass_batches)
    {
        blade_count += batch.blade_count;
        if (batch.index_count == 0 || (mesh_usable(batch.geometry_index) &&
                batch.index_count <= meshes_[batch.geometry_index].index_count &&
                material_usable(batch.material_index)))
        {
            continue;
        }
        // Without indices, a batch keeps its blades but draws nothing.
        batch.index_count = 0;
        ++omitted;
    }
    if (blade_count != gameplay_scene_.grass_blades.size() || blade_count > R5MaxGrassBlades ||
        gameplay_scene_.grass_batches.size() > R5MaxGrassBatches)
    {
        gameplay_scene_.grass_blades.clear();
        gameplay_scene_.grass_batches.clear();
        ++omitted;
    }
    for (R5GpuLightRecord& light : gameplay_scene_.lights)
    {
        if (!material_usable(light.projected_material))
            light.projected_material = R5GameplayInvalidIndex;
    }
    const R5DrawRange distortion =
        r5_stream_draws(gameplay_scene_.draws, R5OrderedStream::Distortion);
    // Without distortion the mask keeps the content of an earlier frame.
    auto& settings = gameplay_scene_.frame.renderer_settings1;
    auto& distortion_area = gameplay_scene_.frame.distortion_area;
    distortion_area = r5_distortion_area(gameplay_scene_);
    gameplay_scene_.water_source = r5_water_source(gameplay_scene_);
    settings[2] = distortion.first != distortion.end && distortion_area[2] > 0.f ? 1 : 0;
    if (settings[1] == 1 && settings[2] == 0)
        settings[1] = 0;
    auto& rain = gameplay_scene_.frame.rain_simulation;
    const bool rain_splash_omitted = rain[2] != R5GameplayInvalidIndex &&
        (!mesh_usable(rain[2]) || rain[3] == 0 ||
            rain[3] > meshes_[rain[2]].index_count);
    if (rain_splash_omitted)
    {
        rain[2] = R5GameplayInvalidIndex;
        rain[3] = 0;
    }
    if ((omitted != 0 || rain_splash_omitted) && !gameplay_omission_reported_)
    {
        emit(DiagnosticSeverity::Warning, "XRAY_R5_GAMEPLAY_OMISSION", VK_SUCCESS,
            "Omitted %u draws%s with unavailable meshes or materials; "
            "later omissions are not reported",
            omitted, rain_splash_omitted ? " and the rain splashes" : "");
        gameplay_omission_reported_ = true;
    }
}

void VulkanCore::destroy_skinned_vertices(SkinnedVertexBuffer& target) noexcept
{
    if (target.buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device_, target.buffer, nullptr);
    if (target.memory != VK_NULL_HANDLE)
        memory_allocator_.free(target.memory);
    target = {};
}

bool VulkanCore::ensure_skinned_vertex_capacity(
    SkinnedVertexBuffer& target, VkDeviceSize capacity, std::string& diagnostics)
{
    if (target.buffer != VK_NULL_HANDLE && target.capacity >= capacity)
        return true;
    constexpr VkDeviceSize minimum = 1024U * 1024U;
    // skinning.hlsl writes whole vectors, and Vulkan promises nothing about addresses.
    constexpr VkDeviceSize alignment = 16;
    SkinnedVertexBuffer grown;
    grown.capacity = std::max(minimum, capacity + capacity / 4U);
    const VkBufferCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = grown.capacity + alignment,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    VkResult result = vkCreateBuffer(device_, &info, nullptr, &grown.buffer);
    if (result == VK_SUCCESS)
        result = memory_allocator_.allocate_for_buffer(
            grown.buffer, R5VulkanMemoryUsage::Device, "skinned vertices", grown.memory);
    if (result != VK_SUCCESS)
    {
        destroy_skinned_vertices(grown);
        diagnostics = "The buffer for skinned vertices was not created: VkResult " +
            std::to_string(static_cast<int>(result));
        return false;
    }
    const VkBufferDeviceAddressInfo address = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .buffer = grown.buffer};
    grown.address = align_up_saturated(vkGetBufferDeviceAddress(device_, &address), alignment);
    // The frame that used the old buffer has finished.
    destroy_skinned_vertices(target);
    target = grown;
    return true;
}

// The scene counts the indices of a draw from those of its mesh, or from those that
// the frame brings. The GPU counts them from the start of the index buffer.
bool VulkanCore::place_draw_indices(std::string& diagnostics)
{
    std::uint32_t frame_first = 0;
    if (!canonical_geometry_arena_.reserve_frame_indices(frame_index_,
            static_cast<std::uint32_t>(gameplay_scene_.dynamic_indices.size()), frame_first,
            diagnostics))
        return false;
    for (R5SceneDraw& draw : gameplay_scene_.draws)
    {
        draw.first_index += (draw.flags & R5GameplayDrawDynamicGeometry) != 0 ? frame_first :
            meshes_[draw.geometry_index].canonical_addresses.first_index;
    }
    return true;
}

// Gives each animated surface a place for its skinned vertices, and the draws a
// geometry record that points to it.
bool VulkanCore::place_skinned_draws(std::string& diagnostics)
{
    std::vector<R5GpuGeometryRecord>& geometries = gameplay_static_cache_.geometries;
    // The records of the last frame followed those of the meshes.
    geometries.resize(meshes_.size());
    skin_batches_.clear();
    skinned_geometries_.clear();
    VkDeviceSize size = 0;
    for (R5SceneDraw& draw : gameplay_scene_.draws)
    {
        const std::uint32_t palette =
            gameplay_scene_.instances[draw.instance_index].skin_palette_offset;
        if (palette == R5GameplayInvalidIndex)
            continue;
        const auto [placed, added] = skinned_geometries_.try_emplace(
            std::uint64_t{draw.geometry_index} << 32U | palette,
            static_cast<std::uint32_t>(geometries.size()));
        if (added)
        {
            const MeshResource& mesh = meshes_[draw.geometry_index];
            for (std::uint32_t first = 0; first < mesh.vertex_count; first += R5SkinBatchVertices)
            {
                skin_batches_.push_back({
                    mesh.canonical_addresses.vertices +
                        VkDeviceSize{first} * sizeof(R5GpuSkinnedVertex),
                    size + VkDeviceSize{first} * sizeof(R5CanonicalVertex),
                    std::min(mesh.vertex_count - first, R5SkinBatchVertices), palette});
            }
            geometries.push_back({0, 12U, 16U, 24U, 0, 0, sizeof(R5CanonicalVertex),
                mesh.canonical_addresses.first_index, mesh.vertex_count, mesh.index_count, 0, 0,
                size});
            size += VkDeviceSize{mesh.vertex_count} * sizeof(R5CanonicalVertex);
        }
        draw.geometry_index = placed->second;
    }
    SkinnedVertexBuffer& target = skinned_vertices_[frame_index_];
    if (!ensure_skinned_vertex_capacity(target, size, diagnostics))
        return false;
    for (R5GpuSkinBatch& batch : skin_batches_)
        batch.target_address += target.address;
    for (std::size_t index = meshes_.size(); index != geometries.size(); ++index)
        geometries[index].vertex_address += target.address;
    return true;
}

bool VulkanCore::upload_gameplay_scene(std::string& diagnostics)
{
    XRAY_PROFILER_ZONE("R5 scene upload");
    const auto upload_begin = std::chrono::steady_clock::now();
    auto profile_begin = upload_begin;
    omit_unusable_gameplay_resources();
    std::vector<std::uint32_t> geometry_generations;
    if (gameplay_static_cache_.valid)
    {
        geometry_generations = gameplay_static_cache_.geometry_generations;
        geometry_generations.resize(meshes_.size(), 0);
        for (std::size_t slot = 0; slot != geometry_generations.size(); ++slot)
        {
            const std::uint32_t generation = geometry_generations[slot];
            if (generation != 0 &&
                (!meshes_[slot].occupied ||
                    meshes_[slot].generation != generation))
            {
                geometry_generations[slot] = 0;
            }
        }
    }
    else
        geometry_generations.assign(meshes_.size(), 0);
    for (const R5SceneDraw& draw : gameplay_scene_.draws)
    {
        if ((draw.flags & R5GameplayDrawDynamicGeometry) != 0 ||
            meshes_[draw.geometry_index].bone_count != 0)
            continue;
        geometry_generations[draw.geometry_index] =
            meshes_[draw.geometry_index].generation;
    }
    for (const R5SceneGrassBatch& batch : gameplay_scene_.grass_batches)
    {
        if (batch.index_count != 0)
        {
            geometry_generations[batch.geometry_index] =
                meshes_[batch.geometry_index].generation;
        }
    }
    const std::uint32_t rain_splash_geometry =
        gameplay_scene_.frame.rain_simulation[2];
    if (rain_splash_geometry != R5GameplayInvalidIndex)
    {
        geometry_generations[rain_splash_geometry] =
            meshes_[rain_splash_geometry].generation;
    }

    std::vector<std::uint32_t> material_generations;
    if (gameplay_static_cache_.valid)
    {
        material_generations = gameplay_static_cache_.material_generations;
        material_generations.resize(sampled_opaque_materials_.size(), 0);
        for (std::size_t slot = 0; slot != material_generations.size(); ++slot)
        {
            const std::uint32_t generation = material_generations[slot];
            if (generation != 0 &&
                (!sampled_opaque_materials_[slot].occupied ||
                    sampled_opaque_materials_[slot].generation != generation))
            {
                material_generations[slot] = 0;
            }
        }
    }
    else
        material_generations.assign(sampled_opaque_materials_.size(), 0);
    for (const R5SceneDraw& draw : gameplay_scene_.draws)
    {
        material_generations[draw.material_index] = sampled_opaque_materials_[draw.material_index].generation;
    }
    for (const R5SceneGrassBatch& batch : gameplay_scene_.grass_batches)
    {
        if (batch.index_count != 0)
        {
            material_generations[batch.material_index] =
                sampled_opaque_materials_[batch.material_index].generation;
        }
    }
    for (const R5GpuLightRecord& light : gameplay_scene_.lights)
    {
        if (light.projected_material != R5GameplayInvalidIndex)
        {
            material_generations[light.projected_material] =
                sampled_opaque_materials_[light.projected_material].generation;
        }
    }

    const R5RenderGraphVulkanLayoutGeneration* active_generation =
        render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
    const std::uint64_t descriptor_generation = active_generation ? active_generation->generation : 0;
    const bool static_cache_matches = gameplay_static_cache_.valid &&
                                      gameplay_static_cache_.descriptor_generation == descriptor_generation &&
                                      gameplay_static_cache_.geometry_generations == geometry_generations &&
                                      gameplay_static_cache_.material_generations == material_generations;
    set_frame_profile_cpu(FrameProfileStage::SceneScan,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());

    profile_begin = std::chrono::steady_clock::now();
    if (!static_cache_matches)
    {
        GameplayStaticCache& candidate = gameplay_static_cache_;
        candidate.valid = false;
        candidate.geometries.resize(meshes_.size());
        candidate.geometry_generations.resize(meshes_.size(), 0);
        for (std::size_t slot = 0; slot != meshes_.size(); ++slot)
        {
            if (geometry_generations[slot] == 0)
            {
                candidate.geometry_generations[slot] = 0;
                candidate.geometries[slot] = {};
                continue;
            }
            if (candidate.geometry_generations[slot] ==
                geometry_generations[slot])
                continue;
            const MeshResource& mesh = meshes_[slot];
            if (mesh.canonical_addresses.vertices == 0)
            {
                diagnostics =
                    "Gameplay mesh slot has no canonical device address";
                return false;
            }
            candidate.geometries[slot] = {
                0, 12U, 16U, 24U, 0, 0, sizeof(R5CanonicalVertex),
                mesh.canonical_addresses.first_index, mesh.vertex_count, mesh.index_count, 0, 0,
                mesh.canonical_addresses.vertices};
            candidate.geometry_generations[slot] =
                geometry_generations[slot];
        }

        candidate.materials.resize(std::max<std::size_t>(sampled_opaque_materials_.size(), 1));
        candidate.material_generations = material_generations;
        const R5RenderGraphDescriptorBindingLayout* texture_binding = nullptr;
        if (active_generation)
        {
            const auto found =
                std::ranges::find_if(active_generation->resolved_plan.shared_sets[1].bindings,
                                     [](const R5RenderGraphDescriptorBindingLayout& binding) {
                                         return binding.semantic_source == "builtin.scene.materialTextures";
                                     });
            if (found != active_generation->resolved_plan.shared_sets[1].bindings.end())
            {
                texture_binding = &*found;
            }
        }

        struct NewGameplayTextureSlot
        {
            TextureResource* texture = nullptr;
            R5RenderGraphBindlessSlot slot;
        };
        std::vector<NewGameplayTextureSlot> new_texture_slots;
        std::vector<R5RenderGraphVulkanDescriptorWrite> texture_writes;
        const auto rollback_texture_slots = [&]() {
            for (auto slot = new_texture_slots.rbegin(); slot != new_texture_slots.rend(); ++slot)
            {
                std::string ignored;
                render_graph_layouts_->release_material_slot(slot->slot, ignored);
                slot->texture->gameplay_descriptor_generation = 0;
                slot->texture->gameplay_descriptor_binding = 0;
                slot->texture->gameplay_descriptor_index = std::numeric_limits<std::uint32_t>::max();
            }
        };
        if (texture_binding)
        {
            try
            {
                new_texture_slots.reserve(candidate.material_generations.size() * 10U);
                texture_writes.reserve(candidate.material_generations.size() * 10U);
                const auto stage_texture = [&](TextureHandle handle,
                                               const char* role) -> bool {
                    if (!valid_handle_value(handle) ||
                        handle.owner != resource_owner_ ||
                        handle.slot >= textures_.size())
                    {
                        diagnostics = std::string("Gameplay material references an unavailable ") + role;
                        return false;
                    }
                    TextureResource& texture = textures_[handle.slot];
                    if (!texture.occupied ||
                        texture.generation != handle.generation ||
                        texture.view == VK_NULL_HANDLE)
                    {
                        diagnostics = std::string("Gameplay material ") + role +
                            " is stale or incomplete";
                        return false;
                    }
                    if (texture.gameplay_descriptor_generation ==
                            active_generation->generation &&
                        texture.gameplay_descriptor_binding ==
                            texture_binding->binding &&
                        texture.gameplay_descriptor_index !=
                            std::numeric_limits<std::uint32_t>::max())
                    {
                        return true;
                    }

                    R5RenderGraphBindlessSlot slot;
                    if (!render_graph_layouts_->allocate_material_slot(
                            texture_binding->binding,
                            R5SpirvDescriptorKind::SampledImage,
                            slot, diagnostics))
                    {
                        return false;
                    }
                    texture.gameplay_descriptor_generation = slot.generation;
                    texture.gameplay_descriptor_binding = slot.binding;
                    texture.gameplay_descriptor_index = slot.array_element;
                    new_texture_slots.push_back({&texture, slot});
                    R5RenderGraphVulkanDescriptorWrite write;
                    write.descriptor_set = 1;
                    write.binding = slot.binding;
                    write.array_element = slot.array_element;
                    write.kind = slot.kind;
                    write.image.imageView = texture.view;
                    write.image.imageLayout =
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    texture_writes.push_back(write);
                    return true;
                };
                for (std::size_t material_index = 0; material_index != candidate.material_generations.size();
                     ++material_index)
                {
                    if (candidate.material_generations[material_index] == 0)
                        continue;
                    const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[material_index];
                    if (!stage_texture(material.texture, "base texture"))
                    {
                        rollback_texture_slots();
                        return false;
                    }
                    if (valid_handle_value(material.lightmap) &&
                        !stage_texture(material.lightmap, "secondary texture"))
                    {
                        rollback_texture_slots();
                        return false;
                    }
                    for (TextureHandle surface_texture :
                         material.surface_textures.handles)
                    {
                        if (material.recipe != R4MaterialRecipe::Terrain &&
                            !valid_handle_value(surface_texture))
                            continue;
                        if (!stage_texture(surface_texture, "surface texture"))
                        {
                            rollback_texture_slots();
                            return false;
                        }
                    }
                }
            }
            catch (...)
            {
                diagnostics = "Host memory allocation failed while staging gameplay textures";
                rollback_texture_slots();
                return false;
            }
            if (!texture_writes.empty() && !render_graph_layouts_->write_active_unused(texture_writes, diagnostics))
            {
                rollback_texture_slots();
                return false;
            }
        }

        for (std::size_t material_index = 0; material_index != candidate.material_generations.size(); ++material_index)
        {
            if (candidate.material_generations[material_index] == 0)
                continue;
            const SampledOpaqueMaterialResource& source = sampled_opaque_materials_[material_index];
            const TextureResource& texture = textures_[source.texture.slot];
            R5GpuMaterialRecord& material = candidate.materials[material_index];
            const auto index = [texture_binding](const TextureResource& used) {
                return static_cast<std::uint16_t>(
                    texture_binding ? used.gameplay_descriptor_index : 0);
            };
            material = {};
            material.base_texture = index(texture);
            const bool lod = source.recipe == R4MaterialRecipe::Lod;
            const bool lightmapped = valid_handle_value(source.lightmap);
            const std::uint16_t second =
                lightmapped ? index(textures_[source.lightmap.slot]) : material.base_texture;
            material.lightmap_texture = second;
            if (source.recipe != R4MaterialRecipe::Terrain)
            {
                // Until a texture arrives, its slot shows a neutral color that is
                // no normal. The surface goes without it until then.
                const auto surface_texture = [&](R4SurfaceTexture kind) {
                    const TextureHandle handle = source.surface_textures
                        .handles[static_cast<std::size_t>(kind)];
                    return texture_binding && sampled_image_ready(handle) ?
                        index(textures_[handle.slot]) : R5GpuNoTexture;
                };
                material.normal_texture = !lod ? surface_texture(R4SurfaceTexture::Bump) :
                    texture_binding && lightmapped ? second : R5GpuNoTexture;
                material.detail_texture = surface_texture(R4SurfaceTexture::Detail);
                material.detail_normal_texture = surface_texture(R4SurfaceTexture::DetailBump);
                material.normal_error_texture = surface_texture(R4SurfaceTexture::BumpError);
                material.detail_normal_error_texture =
                    surface_texture(R4SurfaceTexture::DetailBumpError);
                material.light_texture = surface_texture(R4SurfaceTexture::Light);
            }
            else
            {
                // The mask, four colors, and four normals.
                const auto& handles = source.surface_textures.handles;
                material.normal_texture = index(textures_[handles[0].slot]);
                for (std::size_t layer = 0; layer != material.terrain_layers.size(); ++layer)
                {
                    material.terrain_layers[layer] = {index(textures_[handles[1 + layer].slot]),
                        index(textures_[handles[5 + layer].slot])};
                }
            }
            // R4 lod.ps leaves the material at coordinate 0.
            const float coordinate =
                lod ? 0.f : r4_material_coordinate(source.lighting.thm_material);
            material.flags = static_cast<std::uint32_t>(source.recipe) |
                (!lod && lightmapped ? R5GpuMaterialLightmapped : 0U) |
                (source.surface_textures.steep_parallax ? R5GpuMaterialRelief : 0U) |
                (r5_alpha_reference(source.recipe) != 0 ? R5GpuMaterialCutout : 0U) |
                r5_packed_material(coordinate, source.lighting.emissive_light) << 24U;
            material.detail_scale = source.surface_textures.detail_scale;
        }
        candidate.descriptor_generation = descriptor_generation;
        if (++candidate.revision == 0)
            candidate.revision = 1;
        candidate.valid = true;
    }
    set_frame_profile_cpu(FrameProfileStage::SceneCacheBuild,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    // The second one gives the draws other geometry records.
    if (!place_draw_indices(diagnostics) || !place_skinned_draws(diagnostics))
        return false;
    const std::vector<R5GpuGeometryRecord>& geometries = gameplay_static_cache_.geometries;
    const std::vector<R5GpuMaterialRecord>& materials = gameplay_static_cache_.materials;
    const std::vector<R5CanonicalVertex>& dynamic_vertices =
        gameplay_scene_.dynamic_vertices;
    const std::vector<std::uint16_t>& dynamic_indices =
        gameplay_scene_.dynamic_indices;
    std::array<std::byte, sizeof(R5GpuLightRecord)> neutral_light = {};
    struct Segment
    {
        std::string source;
        const void* data = nullptr;
        VkDeviceSize offset = 0;
        VkDeviceSize size = 0;
        std::size_t data_size = 0;
        // The first bytes, which stay until the static cache changes.
        std::size_t static_size = 0;
    };
    std::vector<Segment> frame_segments;
    const VkDeviceSize alignment =
        std::max<VkDeviceSize>(16, physical_device_properties_.limits.minStorageBufferOffsetAlignment);
    VkDeviceSize frame_capacity = 0;
    const auto append = [&](std::vector<Segment>& segments,
                            VkDeviceSize& required_capacity,
                            std::string source, const void* data,
                            std::size_t data_size,
                            std::size_t static_size = 0) {
        const VkDeviceSize offset = align_up_saturated(required_capacity, alignment);
        const VkDeviceSize stored_size = std::max<VkDeviceSize>(data_size, 16);
        required_capacity = offset + stored_size;
        segments.push_back({std::move(source), data, offset, stored_size, data_size, static_size});
    };
    append(frame_segments, frame_capacity, "builtin.frame.data",
           &gameplay_scene_.frame, sizeof(gameplay_scene_.frame));
    append(frame_segments, frame_capacity, "builtin.frame.sunShadowData",
           &gameplay_scene_.sun_shadow, sizeof(gameplay_scene_.sun_shadow));
    // Before all that changes its size, so that they stay at their place.
    append(frame_segments, frame_capacity, "builtin.scene.materials",
           materials.data(), materials.size() * sizeof(R5GpuMaterialRecord),
           materials.size() * sizeof(R5GpuMaterialRecord));
    // The records of the animated models follow after those of the meshes.
    append(frame_segments, frame_capacity, "builtin.scene.geometries",
           geometries.data(), geometries.size() * sizeof(R5GpuGeometryRecord),
           meshes_.size() * sizeof(R5GpuGeometryRecord));
    append(frame_segments, frame_capacity, "builtin.scene.instances", gameplay_scene_.instances.data(),
           gameplay_scene_.instances.size() * sizeof(R5GpuInstanceRecord));
    append(frame_segments, frame_capacity, "builtin.scene.boxes", gameplay_scene_.boxes.data(),
           gameplay_scene_.boxes.size() * sizeof(R5GpuDrawBox));
    // Filled below, when the place of all vertices is known.
    gpu_draws_.resize(gameplay_scene_.draws.size());
    append(frame_segments, frame_capacity, "builtin.scene.draws", gpu_draws_.data(),
           gpu_draws_.size() * sizeof(R5GpuDrawRecord));
    append(frame_segments, frame_capacity, "builtin.scene.grassBlades",
           gameplay_scene_.grass_blades.data(),
           gameplay_scene_.grass_blades.size() * sizeof(R5GpuGrassBlade));
    gpu_grass_batches_.clear();
    for (const R5SceneGrassBatch& batch : gameplay_scene_.grass_batches)
    {
        // Without indices, a batch draws nothing, and need not have a mesh.
        if (batch.index_count == 0)
            gpu_grass_batches_.emplace_back();
        else
        {
            const R5GpuMaterialRecord& material = materials[batch.material_index];
            gpu_grass_batches_.push_back({geometries[batch.geometry_index].vertex_address,
                material.base_texture, static_cast<float>(material.flags >> 24U) / 255.f, batch.wind,
                batch.wave});
        }
    }
    append(frame_segments, frame_capacity, "builtin.scene.grassBatches", gpu_grass_batches_.data(),
           gpu_grass_batches_.size() * sizeof(R5GpuGrassBatch));
    // record_pending() copies them to the index buffer.
    append(frame_segments, frame_capacity, "indices of the frame", dynamic_indices.data(),
           dynamic_indices.size() * sizeof(std::uint16_t));
    gameplay_uploads_[frame_index_].indices_offset = frame_segments.back().offset;
    append(frame_segments, frame_capacity, "vertices of the frame", dynamic_vertices.data(),
           dynamic_vertices.size() * sizeof(R5CanonicalVertex));
    const VkDeviceSize dynamic_vertices_offset = frame_segments.back().offset;
    const void* light_data = gameplay_scene_.lights.empty() ?
        static_cast<const void*>(neutral_light.data()) :
        static_cast<const void*>(gameplay_scene_.lights.data());
    const std::size_t light_bytes = gameplay_scene_.lights.empty() ?
        neutral_light.size() :
        gameplay_scene_.lights.size() * sizeof(R5GpuLightRecord);
    append(frame_segments, frame_capacity, "builtin.scene.lights",
           light_data, light_bytes);
    static constexpr R5GpuLocalShadowRecord neutral_shadow;
    const bool no_projection = gameplay_scene_.local_shadows.empty();
    append(frame_segments, frame_capacity, "builtin.scene.localShadows",
           no_projection ? &neutral_shadow : gameplay_scene_.local_shadows.data(),
           (no_projection ? 1 : gameplay_scene_.local_shadows.size()) *
               sizeof(R5GpuLocalShadowRecord));
    const std::vector<R5GpuSkinMatrix>& skins = gameplay_scene_.skins;
    append(frame_segments, frame_capacity, "builtin.scene.skins", skins.data(),
           skins.size() * sizeof(R5GpuSkinMatrix));
    append(frame_segments, frame_capacity, "builtin.scene.skinBatches", skin_batches_.data(),
           skin_batches_.size() * sizeof(R5GpuSkinBatch));

    profile_begin = std::chrono::steady_clock::now();
    GameplayUploadFrame& upload = gameplay_uploads_[frame_index_];
    if (!ensure_gameplay_upload_capacity(upload, frame_capacity, diagnostics))
        return false;
    for (std::size_t index = 0; index != gpu_draws_.size(); ++index)
    {
        const R5SceneDraw& draw = gameplay_scene_.draws[index];
        const VkDeviceAddress vertices = (draw.flags & R5GameplayDrawDynamicGeometry) != 0 ?
            upload.address + dynamic_vertices_offset +
                gameplay_scene_.dynamic_geometries[draw.geometry_index].position_offset_bytes :
            geometries[draw.geometry_index].vertex_address;
        gpu_draws_[index] = r5_gpu_draw(draw, vertices, materials[draw.material_index]);
    }
    set_frame_profile_cpu(FrameProfileStage::SceneBufferPrepare,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    profile_begin = std::chrono::steady_clock::now();
    auto flush_segment = [&](const GameplayUploadFrame& target,
                             const Segment& segment) -> bool
    {
        if (segment.size == 0 ||
            (target.memory.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
            return true;
        const VkResult result = memory_allocator_.flush(
            target.memory, segment.offset, segment.size);
        if (result == VK_SUCCESS)
            return true;
        diagnostics = "Failed to flush mapped gameplay segment " +
            segment.source;
        return false;
    };
    for (const Segment& segment : frame_segments)
    {
        std::byte* destination = static_cast<std::byte*>(upload.mapped) +
            segment.offset;
        const std::size_t kept = upload.static_revision == gameplay_static_cache_.revision ?
            segment.static_size : 0;
        if (segment.data_size > kept)
            std::memcpy(destination + kept, static_cast<const std::byte*>(segment.data) + kept,
                segment.data_size - kept);
        if (segment.size > segment.data_size)
            std::memset(destination + segment.data_size, 0,
                static_cast<std::size_t>(segment.size) - segment.data_size);
        if (!flush_segment(upload, segment))
            return false;
    }
    upload.static_revision = gameplay_static_cache_.revision;
    set_frame_profile_cpu(FrameProfileStage::SceneBufferCopy,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    profile_begin = std::chrono::steady_clock::now();
    upload.resources.clear();
    upload.resources.reserve(frame_segments.size() + 1);
    for (const Segment& segment : frame_segments)
        upload.resources.push_back({segment.source, upload.buffer, segment.offset, segment.size});
    upload.resources.push_back({"builtin.scene.skinnedVertices",
        skinned_vertices_[frame_index_].buffer, 0, VK_WHOLE_SIZE});
    // Without a mesh there is no index buffer, and nothing reads this.
    const VkBuffer indices = canonical_geometry_arena_.index_buffer();
    upload.resources.push_back({"builtin.scene.indices",
        indices != VK_NULL_HANDLE ? indices : upload.buffer, 0, VK_WHOLE_SIZE});

    const R5RenderGraphVulkanLayoutGeneration* generation =
        render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
    if (!generation)
        return true;
    const std::vector<R5RenderGraphVulkanDescriptorWrite> writes =
        build_r5_render_graph_external_buffer_descriptor_writes(
            *generation, frame_index_, upload.resources);
    const bool written = writes.empty() ||
        render_graph_layouts_->write_active_frame(
            frame_index_, writes, diagnostics);
    set_frame_profile_cpu(FrameProfileStage::SceneDescriptors,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    if (written && static_cache_matches && !gameplay_static_cache_reported_)
    {
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - upload_begin).count();
        const auto arena = canonical_geometry_arena_.statistics();
        emit(DiagnosticSeverity::Info, "XRAY_R5_GAMEPLAY_CACHE", VK_SUCCESS,
            "arena chunks=%u oversize=%u used=%.1f MiB allocated=%.1f MiB; "
            "staging=%.1f MiB pending=%.1f MiB uploaded=%.1f MiB; "
            "frame upload %.2f ms",
            arena.device.chunk_count, arena.device.oversize_chunk_count,
            static_cast<double>(arena.device.used_bytes) / (1024.0 * 1024.0),
            static_cast<double>(arena.device.allocated_bytes) / (1024.0 * 1024.0),
            static_cast<double>(arena.staging_allocated_bytes) / (1024.0 * 1024.0),
            static_cast<double>(arena.pending_bytes) / (1024.0 * 1024.0),
            static_cast<double>(arena.uploaded_bytes) / (1024.0 * 1024.0),
            elapsed_ms);
        gameplay_static_cache_reported_ = true;
    }
    return written;
}

bool VulkanCore::publish_gameplay_scene(
    R5GameplaySceneSnapshot& snapshot,
    const R5GameplayEnvironmentImages& environment) noexcept
{
    if (!frame_acquired_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed))
    {
        return false;
    }
    auto profile_begin = std::chrono::steady_clock::now();
    std::swap(gameplay_scene_, snapshot);
    gameplay_scene_.frame.renderer_settings0[3] = 1;
    gameplay_environment_images_ = environment;
    set_frame_profile_cpu(FrameProfileStage::ScenePublish,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    std::string diagnostics;
    try
    {
        profile_begin = std::chrono::steady_clock::now();
        if (!upload_gameplay_scene(diagnostics))
        {
            emit(DiagnosticSeverity::Error, "XRAY_R5_GAMEPLAY_UPLOAD",
                VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
            return false;
        }
        set_frame_profile_cpu(FrameProfileStage::SceneUpload,
            std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - profile_begin).count());
    }
    catch (const std::bad_alloc&)
    {
        emit(DiagnosticSeverity::Error, "XRAY_R5_GAMEPLAY_UPLOAD",
            VK_ERROR_OUT_OF_HOST_MEMORY,
            "Host memory allocation failed while caching gameplay data");
        return false;
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "XRAY_R5_GAMEPLAY_UPLOAD",
            VK_ERROR_UNKNOWN,
            "Unexpected exception while caching gameplay data");
        return false;
    }
    if (!gameplay_scene_reported_ && !gameplay_scene_.draws.empty())
    {
        emit(DiagnosticSeverity::Info, "XRAY_R5_GAMEPLAY_SCENE", VK_SUCCESS,
            "Graph-owned gameplay snapshot: %u instances, %u draws",
            static_cast<unsigned>(gameplay_scene_.instances.size()),
            static_cast<unsigned>(gameplay_scene_.draws.size()));
        gameplay_scene_reported_ = true;
    }
    gameplay_published_ = true;
    return true;
}

bool VulkanCore::upload_empty_gameplay_scene()
{
    clear_r5_gameplay_scene_content(gameplay_scene_);
    std::string diagnostics;
    if (upload_gameplay_scene(diagnostics))
        return true;
    emit(DiagnosticSeverity::Error, "XRAY_R5_GAMEPLAY_UPLOAD",
        VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
    return false;
}

bool VulkanCore::immediate_submit(VkCommandBuffer command) noexcept
{
    if (!check(vkEndCommandBuffer(command), "vkEndCommandBuffer(immediate)"))
        return false;
    VkFence fence = VK_NULL_HANDLE;
    const VkFenceCreateInfo fence_info = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (!check(vkCreateFence(device_, &fence_info, nullptr, &fence), "vkCreateFence(immediate)"))
        return false;
    VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &command,
    };
    VkResult result = VK_SUCCESS;
    {
        std::lock_guard queue_lock(graphics_queue_mutex_);
        result = vkQueueSubmit(graphics_queue_, 1, &submit, fence);
    }
    if (result == VK_SUCCESS)
        result = vkWaitForFences(device_, 1, &fence, VK_TRUE, std::numeric_limits<std::uint64_t>::max());
    vkDestroyFence(device_, fence, nullptr);
    if (result != VK_SUCCESS)
        return check(result, "immediate upload submission");
    return true;
}

TextureHandle VulkanCore::reserve_sampled_image(
    const SampledImageInfo& anticipated) noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (!initialized_ || device_ == VK_NULL_HANDLE || fatal_ ||
        anticipated.width == 0 || anticipated.height == 0 ||
        anticipated.mip_levels == 0 || anticipated.array_layers == 0 ||
        anticipated.srgb != texture_format_srgb(anticipated.format) ||
        sampled_image_allocation_exhausted_)
        return {};
    try
    {
        TextureResource resource;
        resource.info = anticipated;
        resource.image = anticipated.cube ? neutral_environment_image_ : neutral_light_image_;
        resource.view = anticipated.cube ? neutral_environment_view_ :
            anticipated.array_layers > 1 ? neutral_black_array_view_ : placeholder_view_;
        resource.loading = true;
        resource.occupied = true;
        if (!create_sampled_image_descriptors(resource, resource.view))
            return {};
        const R5SampledImageTicket ticket = sampled_image_ledger_.reserve();
        if (ticket.slot >= TextureHandle::InvalidSlot)
        {
            destroy_texture_resource(resource);
            return {};
        }
        if (textures_.size() <= ticket.slot)
            textures_.resize(static_cast<std::size_t>(ticket.slot) + 1);
        resource.generation = ticket.generation;
        textures_[ticket.slot] = std::move(resource);
        return {resource_owner_, ticket.slot, ticket.generation};
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "reserve_sampled_image",
            VK_ERROR_OUT_OF_HOST_MEMORY, "Could not reserve sampled-image fallback state");
        return {};
    }
}

bool VulkanCore::enqueue_sampled_image(TextureHandle handle,
    R5PreparedSampledImage&& image) noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= textures_.size() ||
        !valid(validate_texture_image(image.description())))
        return false;
    TextureResource& texture = textures_[handle.slot];
    const R5SampledImageTicket ticket = {handle.slot, handle.generation};
    const auto* state = sampled_image_ledger_.entry(ticket);
    if (!texture.occupied || texture.generation != handle.generation ||
        !state || state->residency != R5SampledImageResidency::Preparing)
        return false;
    try
    {
        texture.reduced_mips = image.cube ? 0 : fit_texture_memory(image);
        texture.info = {
            .format = image.format, .width = image.width, .height = image.height,
            .mip_levels = image.mip_levels, .array_layers = image.array_layers,
            .cube = image.cube, .srgb = texture_format_srgb(image.format),
            .largest_alpha = image.largest_alpha};
        pending_texture_uploads_.push_back({ticket, std::move(image)});
        sampled_image_streaming_wake_.notify_one();
        return true;
    }
    catch (...)
    {
        sampled_image_ledger_.mark_failed(ticket);
        return false;
    }
}

R5TextureMemory VulkanCore::texture_memory() const
{
    const auto budgets = memory_allocator_.heap_budgets();
    VkPhysicalDeviceMemoryProperties memory = {};
    vkGetPhysicalDeviceMemoryProperties(physical_device_, &memory);
    R5VulkanHeapBudget device_heap;
    for (std::uint32_t heap = 0; heap != memory.memoryHeapCount; ++heap)
    {
        if ((memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0 &&
            budgets[heap].budget > device_heap.budget)
            device_heap = budgets[heap];
    }
    // Memory that comes back once the frames in flight have finished.
    std::uint64_t retired = 0;
    for (const RetiredTextureResource& texture : retired_textures_)
        retired += texture.resource.owns_image ? texture.resource.memory.size : 0;

    const VkPhysicalDeviceType type = physical_device_properties_.deviceType;
    R5TextureMemory result;
    result.shared = type == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ||
        type == VK_PHYSICAL_DEVICE_TYPE_CPU;
    // Mesa's software driver reports only the free memory as the budget.
    result.budget = type == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : device_heap.budget;
    result.used = device_heap.usage - std::min<std::uint64_t>(device_heap.usage, retired);
    for (const PendingTextureUpload& pending : pending_texture_uploads_)
        result.used += pending.image.data.size();
    result.used += preparing_texture_bytes_;
    if (result.shared)
    {
        result.system_available = available_system_memory_();
        if (result.system_available != 0)
            result.system_available += retired;
    }
    return result;
}

std::uint64_t VulkanCore::texture_bytes() const
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    std::uint64_t bytes = 0;
    for (const TextureResource& texture : textures_)
        bytes += texture.owns_image ? texture.memory.size : 0;
    for (const RetiredTextureResource& texture : retired_textures_)
        bytes += texture.resource.owns_image ? texture.resource.memory.size : 0;
    return bytes;
}

bool VulkanCore::texture_memory_short(std::uint64_t bytes) const
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    const R5TextureMemory memory = texture_memory();
    return memory.used + bytes + R5TextureShrinkRoom > r5_texture_memory_limit(memory);
}

std::uint32_t VulkanCore::fit_texture_memory(R5PreparedSampledImage& image)
{
    const R5TextureMemory memory = texture_memory();
    const std::uint64_t limit = r5_texture_memory_limit(memory);
    const std::uint32_t mips = r5_mips_over_limit(image, memory.used, limit);
    if (mips == 0)
        return 0;
    r5_drop_mips(image, mips);
    if (!texture_memory_reported_)
    {
        texture_memory_reported_ = true;
        emit(DiagnosticSeverity::Warning, "texture memory", VK_SUCCESS,
            "Textures now load at a lower resolution until memory is free again: "
            "%llu MB are used, the limit is %llu MB, the system has %llu MB left",
            static_cast<unsigned long long>(memory.used >> 20),
            static_cast<unsigned long long>(limit >> 20),
            static_cast<unsigned long long>(memory.system_available >> 20));
    }
    return mips;
}

std::vector<TextureHandle> VulkanCore::reload_reduced_textures()
{
    // More than one frame can upload would only wait in system memory.
    constexpr std::uint64_t MaximumBytes = 64ULL << 20U;
    std::vector<TextureHandle> handles;
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (preparing_texture_upload_ || !pending_texture_uploads_.empty() ||
        !submitted_texture_uploads_.empty() ||
        std::ranges::none_of(textures_, [](const TextureResource& texture) {
            return texture.occupied && texture.reduced_mips != 0; }))
    {
        return handles;
    }
    const R5TextureMemory memory = texture_memory();
    const std::uint64_t limit = r5_texture_memory_limit(memory);
    std::uint64_t bytes = 0;
    for (std::uint32_t slot = 0; slot != textures_.size() && bytes < MaximumBytes; ++slot)
    {
        TextureResource& texture = textures_[slot];
        if (!texture.occupied || !texture.resident || texture.reduced_mips == 0)
            continue;
        // The old image stays until the new one has arrived.
        const std::uint64_t full = texture.memory.size << (2U * texture.reduced_mips);
        // Within the shrink room, they would only lose their mips again.
        if (memory.used + bytes + full + R5TextureShrinkRoom > limit ||
            !sampled_image_ledger_.mark_reloading({slot, texture.generation}))
            continue;
        bytes += full;
        handles.push_back({resource_owner_, slot, texture.generation});
    }
    return handles;
}

void VulkanCore::set_system_memory_probe(std::uint64_t (*probe)() noexcept) noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    available_system_memory_ = probe;
}

bool VulkanCore::fail_sampled_image(TextureHandle handle) noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= textures_.size())
        return false;
    TextureResource& texture = textures_[handle.slot];
    const R5SampledImageTicket ticket = {handle.slot, handle.generation};
    if (!texture.occupied || texture.generation != handle.generation ||
        !sampled_image_ledger_.mark_failed(ticket))
        return false;
    texture.loading = false;
    return true;
}

TextureHandle VulkanCore::create_sampled_image(const TextureImageDescription& image) noexcept
{
    if (!initialized_ || device_ == VK_NULL_HANDLE || fatal_ ||
        !valid(validate_texture_image(image)))
    {
        emit(DiagnosticSeverity::Error, "create_sampled_image", VK_ERROR_INITIALIZATION_FAILED,
            "R5 sampled image data or Vulkan core state is invalid");
        return {};
    }
    if (sampled_image_allocation_exhausted_)
        return {};

    try
    {
        const VkFormat format = texture_format(image.format);
        if (image.data_size > std::numeric_limits<VkDeviceSize>::max())
        {
            emit(DiagnosticSeverity::Error, "create_sampled_image", VK_ERROR_OUT_OF_HOST_MEMORY,
                "R5 sampled-image payload exceeds Vulkan device-size limits");
            return {};
        }
        VkFormatProperties format_properties = {};
        vkGetPhysicalDeviceFormatProperties(physical_device_, format, &format_properties);
        const VkFormatFeatureFlags required_format_features =
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if ((format_properties.optimalTilingFeatures & required_format_features) != required_format_features)
        {
            emit(DiagnosticSeverity::Error, "create_sampled_image", VK_ERROR_FORMAT_NOT_SUPPORTED,
                "Requested R5 sampled-image format lacks sampled-image or transfer-destination support");
            return {};
        }
        const SampledImageInfo info = {
            .format = image.format,
            .width = image.width,
            .height = image.height,
            .mip_levels = image.mip_levels,
            .array_layers = image.array_layers,
            .cube = image.cube,
            .srgb = texture_format_srgb(image.format)};
        const TextureHandle handle = reserve_sampled_image(info);
        if (!valid_handle_value(handle))
            return {};
        R5PreparedSampledImage prepared;
        prepared.format = image.format;
        prepared.width = image.width;
        prepared.height = image.height;
        prepared.mip_levels = image.mip_levels;
        prepared.array_layers = image.array_layers;
        prepared.cube = image.cube;
        prepared.data.resize(image.data_size);
        std::memcpy(prepared.data.data(), image.data, image.data_size);
        prepared.subresources.assign(image.subresources,
            image.subresources + image.subresource_count);
        if (!enqueue_sampled_image(handle, std::move(prepared)))
        {
            destroy_sampled_image(handle);
            return {};
        }
        return handle;
    }
    catch (const std::bad_alloc&)
    {
        emit(DiagnosticSeverity::Error, "create_sampled_image", VK_ERROR_OUT_OF_HOST_MEMORY,
            "Host memory allocation failed");
        return {};
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "create_sampled_image", VK_ERROR_UNKNOWN,
            "Unexpected exception while creating a sampled image");
        return {};
    }
}

bool VulkanCore::create_sampled_image_descriptors(
    TextureResource& resource, VkImageView view) noexcept
{
    VkDescriptorSetAllocateInfo descriptor_info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptor_pool_,
        .descriptorSetCount = 1,
        .pSetLayouts = &sampled_image_layout_,
    };
    if (!check_upload(vkAllocateDescriptorSets(device_, &descriptor_info,
            &resource.descriptor_set), "vkAllocateDescriptorSets(sampled)"))
        return false;
    const VkDescriptorImageInfo descriptor_image = {
        .sampler = clamp_sampler_, .imageView = view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const VkWriteDescriptorSet write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = resource.descriptor_set, .dstBinding = 0,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        .pImageInfo = &descriptor_image};
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);

    descriptor_info.pSetLayouts = &ui_layout_;
    if (!check_upload(vkAllocateDescriptorSets(device_, &descriptor_info,
            &resource.ui_descriptor_set), "vkAllocateDescriptorSets(R4 UI)"))
    {
        vkFreeDescriptorSets(device_, descriptor_pool_, 1,
            &resource.descriptor_set);
        resource.descriptor_set = VK_NULL_HANDLE;
        return false;
    }
    const VkDescriptorBufferInfo ui_constants = {
        .buffer = ui_constants_buffer_, .offset = 0,
        .range = R4StaticGlobalsSize};
    const VkDescriptorImageInfo ui_sampler = {
        .sampler = clamp_sampler_, .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    const VkDescriptorImageInfo ui_image = {
        .imageView = view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    const std::array<VkWriteDescriptorSet, 3> ui_writes = {{
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
         .dstSet = resource.ui_descriptor_set, .dstBinding = 2,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
         .pBufferInfo = &ui_constants},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
         .dstSet = resource.ui_descriptor_set, .dstBinding = 6,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
         .pImageInfo = &ui_sampler},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
         .dstSet = resource.ui_descriptor_set, .dstBinding = 7,
         .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
         .pImageInfo = &ui_image},
    }};
    vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(ui_writes.size()),
        ui_writes.data(), 0, nullptr);
    return true;
}

bool VulkanCore::create_sampled_image_streaming_resources() noexcept
{
    const VkCommandPoolCreateInfo pool_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT |
            VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = graphics_family_};
    if (!check(vkCreateCommandPool(device_, &pool_info, nullptr,
            &sampled_image_command_pool_),
            "vkCreateCommandPool(R5 sampled-image upload)"))
        return false;
    const VkSemaphoreTypeCreateInfo timeline_info = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE,
        .initialValue = 0};
    const VkSemaphoreCreateInfo semaphore_info = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &timeline_info};
    if (!check(vkCreateSemaphore(device_, &semaphore_info, nullptr,
            &graphics_timeline_), "vkCreateSemaphore(R5 graphics timeline)"))
    {
        vkDestroyCommandPool(device_, sampled_image_command_pool_, nullptr);
        sampled_image_command_pool_ = VK_NULL_HANDLE;
        return false;
    }
    try
    {
        sampled_image_upload_stop_ = false;
        sampled_image_upload_thread_ = std::thread(
            [this] { sampled_image_upload_worker(); });
        return true;
    }
    catch (...)
    {
        vkDestroySemaphore(device_, graphics_timeline_, nullptr);
        graphics_timeline_ = VK_NULL_HANDLE;
        vkDestroyCommandPool(device_, sampled_image_command_pool_, nullptr);
        sampled_image_command_pool_ = VK_NULL_HANDLE;
        return false;
    }
}

// Creates and fills the images without the lock. That takes many milliseconds, and the
// render thread needs the lock for each new material.
void VulkanCore::submit_sampled_image_uploads(
    std::uint64_t completed_value, std::unique_lock<std::mutex>& streaming_lock) noexcept
{
    if (pending_texture_uploads_.empty())
        return;
    XRAY_PROFILER_ZONE("R5 upload textures");

    struct PreparedCopy
    {
        PendingTextureUpload upload;
        R5SampledImageStagingRange staging;
        SubmittedTextureUpload submitted;
        bool ready = false;
    };
    std::vector<PreparedCopy> copies;
    copies.reserve(pending_texture_uploads_.size());
    constexpr std::size_t UploadBudgetBytes = 32u * 1024u * 1024u;
    std::size_t selected_count = 0;
    std::size_t selected_bytes = 0;
    for (PendingTextureUpload& pending : pending_texture_uploads_)
    {
        if (!copies.empty() && selected_bytes + pending.image.data.size() > UploadBudgetBytes)
            break;
        ++selected_count;
        const auto* state = sampled_image_ledger_.entry(pending.ticket);
        if (!state || state->residency != R5SampledImageResidency::Preparing)
            continue;
        PreparedCopy copy;
        copy.upload = std::move(pending);
        if (!sampled_image_staging_layout_.reserve(copy.upload.image.data.size(), 16,
                completed_value, copy.staging))
        {
            sampled_image_ledger_.mark_failed(copy.upload.ticket);
            continue;
        }
        selected_bytes += copy.upload.image.data.size();
        copies.push_back(std::move(copy));
    }
    pending_texture_uploads_.erase(pending_texture_uploads_.begin(),
        pending_texture_uploads_.begin() + static_cast<std::ptrdiff_t>(selected_count));
    if (copies.empty())
        return;

    std::vector<std::size_t> chunk_capacities;
    for (const auto& chunk : sampled_image_staging_layout_.chunks())
        chunk_capacities.push_back(chunk.capacity);
    preparing_texture_upload_ = true;
    preparing_texture_bytes_ = selected_bytes;
    streaming_lock.unlock();

    // Only this thread uses the staging buffers while it prepares an upload.
    while (sampled_image_staging_chunks_.size() < chunk_capacities.size())
    {
        SampledImageStagingChunk chunk;
        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = static_cast<VkDeviceSize>(chunk_capacities[sampled_image_staging_chunks_.size()]),
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
        if (!check_upload(vkCreateBuffer(device_, &buffer_info, nullptr, &chunk.buffer),
                "vkCreateBuffer(R5 sampled-image staging)"))
            break;
        if (!check_upload(memory_allocator_.allocate_for_buffer(chunk.buffer,
                R5VulkanMemoryUsage::Upload, "R5 sampled-image staging",
                chunk.memory), "VMA allocate(R5 sampled-image staging)"))
        {
            vkDestroyBuffer(device_, chunk.buffer, nullptr);
            break;
        }
        chunk.properties = chunk.memory.properties;
        if (!check_upload(memory_allocator_.map(chunk.memory, &chunk.mapped),
                "vmaMapMemory(R5 sampled-image staging)"))
        {
            vkDestroyBuffer(device_, chunk.buffer, nullptr);
            memory_allocator_.free(chunk.memory);
            break;
        }
        sampled_image_staging_chunks_.push_back(chunk);
    }
    for (PreparedCopy& copy : copies)
    {
        if (copy.staging.chunk >= sampled_image_staging_chunks_.size())
            continue;
        const VkFormat format = texture_format(copy.upload.image.format);
        const VkImageCreateInfo image_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .flags = copy.upload.image.cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0u,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format,
            .extent = {copy.upload.image.width, copy.upload.image.height, 1},
            .mipLevels = copy.upload.image.mip_levels,
            .arrayLayers = copy.upload.image.array_layers,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
        if (!check_upload(vkCreateImage(device_, &image_info, nullptr,
                &copy.submitted.image), "vkCreateImage(R5 streamed sampled image)"))
            continue;
        const VkResult allocation_result = memory_allocator_.allocate_for_image(
            copy.submitted.image, R5VulkanMemoryUsage::Device,
            "R5 streamed sampled image", copy.submitted.memory);
        if (!check_upload(allocation_result, "VMA allocate(R5 streamed sampled image)"))
            continue;
        preparing_texture_bytes_ -= copy.upload.image.data.size();
        const VkImageViewCreateInfo view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = copy.submitted.image,
            .viewType = copy.upload.image.cube
                ? (copy.upload.image.array_layers == 6 ? VK_IMAGE_VIEW_TYPE_CUBE : VK_IMAGE_VIEW_TYPE_CUBE_ARRAY)
                : (copy.upload.image.array_layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D),
            .format = format,
            .components = copy.upload.image.format == TextureFormat::A8Unorm
                ? VkComponentMapping{VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE,
                    VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_R}
                : VkComponentMapping{},
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0,
                copy.upload.image.mip_levels, 0, copy.upload.image.array_layers}};
        if (!check_upload(vkCreateImageView(device_, &view_info, nullptr,
                &copy.submitted.view), "vkCreateImageView(R5 streamed sampled image)"))
            continue;
        std::vector<std::byte>& data = copy.upload.image.data;
        std::memcpy(static_cast<std::byte*>(sampled_image_staging_chunks_[copy.staging.chunk].mapped) +
            copy.staging.offset, data.data(), data.size());
        data = {};
        copy.ready = true;
    }
    for (auto& chunk : sampled_image_staging_chunks_)
    {
        if (!(chunk.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) &&
            !check_upload(memory_allocator_.flush(chunk.memory),
                "vmaFlushAllocation(R5 sampled-image staging)"))
        {
            for (PreparedCopy& copy : copies)
                copy.ready = false;
        }
    }

    streaming_lock.lock();
    preparing_texture_upload_ = false;
    preparing_texture_bytes_ = 0;
    // Later batches must not depend on a chunk that could not be allocated.
    sampled_image_staging_layout_.truncate(sampled_image_staging_chunks_.size());

    SampledImageUploadBatch batch;
    // The numbers must rise in the order of the submissions.
    batch.timeline_value = next_graphics_timeline_value_++;
    for (const PreparedCopy& copy : copies)
        sampled_image_staging_layout_.submit(copy.staging, batch.timeline_value);
    const auto fail_copy = [&](PreparedCopy& failed) noexcept
    {
        if (failed.submitted.view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, failed.submitted.view, nullptr);
        if (failed.submitted.image != VK_NULL_HANDLE)
            vkDestroyImage(device_, failed.submitted.image, nullptr);
        if (failed.submitted.memory != VK_NULL_HANDLE)
            memory_allocator_.free(failed.submitted.memory);
        failed.submitted = {};
        failed.ready = false;
        sampled_image_ledger_.mark_failed(failed.upload.ticket);
    };
    const auto abandon_batch = [&]() noexcept
    {
        sampled_image_staging_layout_.cancel(batch.timeline_value);
        for (PreparedCopy& abandoned : copies)
            fail_copy(abandoned);
        if (batch.command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, sampled_image_command_pool_, 1, &batch.command);
    };

    for (PreparedCopy& copy : copies)
    {
        // The texture can be gone since the lock was released.
        const auto* state = sampled_image_ledger_.entry(copy.upload.ticket);
        if (!copy.ready || !state || state->residency != R5SampledImageResidency::Preparing)
            fail_copy(copy);
    }

    const VkCommandBufferAllocateInfo command_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = sampled_image_command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    if (!check_upload(vkAllocateCommandBuffers(device_, &command_info, &batch.command),
            "vkAllocateCommandBuffers(R5 sampled-image batch)"))
    {
        batch.command = VK_NULL_HANDLE;
        return abandon_batch();
    }
    const VkCommandBuffer command = batch.command;
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    if (!check_upload(vkBeginCommandBuffer(command, &begin_info),
            "vkBeginCommandBuffer(R5 sampled-image batch)"))
        return abandon_batch();

    for (PreparedCopy& copy : copies)
    {
        if (!copy.ready)
            continue;
        const auto& staging = sampled_image_staging_chunks_[copy.staging.chunk];
        const VkImageMemoryBarrier2 to_transfer = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_NONE,
            .srcAccessMask = VK_ACCESS_2_NONE,
            .dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = copy.submitted.image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0,
                copy.upload.image.mip_levels, 0, copy.upload.image.array_layers}};
        const VkDependencyInfo to_transfer_dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers = &to_transfer};
        vkCmdPipelineBarrier2(command, &to_transfer_dependency);

        std::vector<VkBufferImageCopy2> regions;
        regions.reserve(copy.upload.image.subresources.size());
        for (const TextureSubresource& source : copy.upload.image.subresources)
        {
            regions.push_back({
                .sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2,
                .bufferOffset = static_cast<VkDeviceSize>(copy.staging.offset + source.data_offset),
                .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, source.mip_level,
                    source.array_layer, 1},
                .imageExtent = {source.width, source.height, 1}});
        }
        const VkCopyBufferToImageInfo2 copy_info = {
            .sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2,
            .srcBuffer = staging.buffer,
            .dstImage = copy.submitted.image,
            .dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .regionCount = static_cast<std::uint32_t>(regions.size()),
            .pRegions = regions.data()};
        vkCmdCopyBufferToImage2(command, &copy_info);

        const VkImageMemoryBarrier2 to_sampled = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
            .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = copy.submitted.image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0,
                copy.upload.image.mip_levels, 0, copy.upload.image.array_layers}};
        const VkDependencyInfo to_sampled_dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers = &to_sampled};
        vkCmdPipelineBarrier2(command, &to_sampled_dependency);

        copy.submitted.ticket = copy.upload.ticket;
        batch.uploads.push_back(copy.submitted);
        sampled_image_ledger_.mark_uploading(copy.upload.ticket, batch.timeline_value);
    }
    if (batch.uploads.empty())
        return abandon_batch();
    if (!check_upload(vkEndCommandBuffer(command),
            "vkEndCommandBuffer(R5 sampled-image batch)"))
        return abandon_batch();
    const VkCommandBufferSubmitInfo command_submit = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = command};
    const VkSemaphoreSubmitInfo signal = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = graphics_timeline_,
        .value = batch.timeline_value,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT};
    const VkSubmitInfo2 submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &command_submit,
        .signalSemaphoreInfoCount = 1,
        .pSignalSemaphoreInfos = &signal};
    {
        std::lock_guard queue_lock(graphics_queue_mutex_);
        if (!check_upload(vkQueueSubmit2(graphics_queue_, 1, &submit, VK_NULL_HANDLE),
                "vkQueueSubmit2(R5 sampled-image batch)"))
            return abandon_batch();
    }
    last_graphics_timeline_value_ = batch.timeline_value;
    submitted_texture_uploads_.push_back(std::move(batch));
}

bool VulkanCore::publish_completed_sampled_image_uploads(
    std::uint64_t completed_value) noexcept
{
    const auto completed = sampled_image_ledger_.collect_resident(completed_value);
    for (const R5SampledImageTicket ticket : completed)
    {
        SubmittedTextureUpload* uploaded = nullptr;
        for (auto& batch : submitted_texture_uploads_)
        {
            if (batch.timeline_value > completed_value)
                continue;
            const auto found = std::find_if(batch.uploads.begin(), batch.uploads.end(),
                [ticket](const SubmittedTextureUpload& candidate) { return candidate.ticket == ticket; });
            if (found != batch.uploads.end())
            {
                uploaded = &*found;
                break;
            }
        }
        if (!uploaded || ticket.slot >= textures_.size())
            continue;
        TextureResource& texture = textures_[ticket.slot];
        if (!texture.occupied || texture.generation != ticket.generation)
            continue;

        TextureResource replacement;
        replacement.info = texture.info;
        if (!create_sampled_image_descriptors(replacement, uploaded->view))
        {
            // The batch cleanup below destroys the uploaded image.
            sampled_image_ledger_.mark_failed(ticket);
            continue;
        }

        if (render_graph_layouts_ &&
            texture.gameplay_descriptor_index != std::numeric_limits<std::uint32_t>::max())
        {
            const R5RenderGraphBindlessSlot slot = {
                texture.gameplay_descriptor_generation,
                texture.gameplay_descriptor_binding,
                texture.gameplay_descriptor_index,
                R5SpirvDescriptorKind::SampledImage};
            std::string diagnostics;
            if (!render_graph_layouts_->release_material_slot_if_current(slot, diagnostics))
            {
                emit(DiagnosticSeverity::Error, "release fallback gameplay texture slot",
                    VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
                return false;
            }
            texture.gameplay_descriptor_generation = 0;
            texture.gameplay_descriptor_binding = 0;
            texture.gameplay_descriptor_index = std::numeric_limits<std::uint32_t>::max();
        }

        RetiredDescriptorSets retired;
        retired.timeline_value = last_graphics_timeline_value_;
        retired.sets.push_back(texture.descriptor_set);
        retired.sets.push_back(texture.ui_descriptor_set);
        for (auto& material : sampled_opaque_materials_)
        {
            if (!material.occupied)
                continue;
            if (material.texture == TextureHandle{resource_owner_, ticket.slot, ticket.generation})
                material.descriptor_set = replacement.descriptor_set;
        }
        if (!retired.sets.empty())
            retired_texture_descriptor_sets_.push_back(std::move(retired));
        texture.descriptor_set = replacement.descriptor_set;
        texture.ui_descriptor_set = replacement.ui_descriptor_set;
        if (texture.owns_image)
        {
            // The smaller version of a texture that was loaded again.
            RetiredTextureResource old;
            old.timeline_value = last_graphics_timeline_value_;
            old.resource.image = texture.image;
            old.resource.memory = texture.memory;
            old.resource.view = texture.view;
            old.resource.owns_image = true;
            retired_textures_.push_back(std::move(old));
        }
        texture.image = uploaded->image;
        texture.memory = uploaded->memory;
        texture.view = uploaded->view;
        texture.owns_image = true;
        texture.resident = true;
        texture.loading = false;
        gameplay_static_cache_.valid = false;
        uploaded->image = VK_NULL_HANDLE;
        uploaded->memory = VK_NULL_HANDLE;
        uploaded->view = VK_NULL_HANDLE;
    }

    for (auto entry = submitted_texture_uploads_.begin();
         entry != submitted_texture_uploads_.end();)
    {
        if (entry->timeline_value > completed_value)
        {
            ++entry;
            continue;
        }
        for (auto& upload : entry->uploads)
        {
            if (upload.view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, upload.view, nullptr);
            if (upload.image != VK_NULL_HANDLE)
                vkDestroyImage(device_, upload.image, nullptr);
            if (upload.memory != VK_NULL_HANDLE)
                memory_allocator_.free(upload.memory);
        }
        if (entry->command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, sampled_image_command_pool_, 1, &entry->command);
        entry = submitted_texture_uploads_.erase(entry);
    }
    return true;
}

void VulkanCore::collect_retired_sampled_images(
    std::uint64_t completed_value) noexcept
{
    sampled_image_staging_layout_.collect(completed_value);
    // Textures arrive in bursts. Keep the staging memory between them, and give
    // it back about two seconds after the last one.
    constexpr std::uint32_t StagingIdleFrames = 120;
    if (preparing_texture_upload_ || !pending_texture_uploads_.empty() ||
        !submitted_texture_uploads_.empty())
        sampled_image_staging_idle_frames_ = 0;
    else if (!sampled_image_staging_chunks_.empty() &&
        ++sampled_image_staging_idle_frames_ >= StagingIdleFrames)
    {
        emit(DiagnosticSeverity::Info, "XRAY_R5_TEXTURE_STAGING", VK_SUCCESS,
            "Released %zu idle staging buffers", sampled_image_staging_chunks_.size());
        destroy_sampled_image_staging();
        sampled_image_staging_idle_frames_ = 0;
    }
    for (auto entry = retired_texture_descriptor_sets_.begin();
         entry != retired_texture_descriptor_sets_.end();)
    {
        if (entry->timeline_value > completed_value)
        {
            ++entry;
            continue;
        }
        if (!entry->sets.empty())
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(entry->sets.size()), entry->sets.data());
        entry = retired_texture_descriptor_sets_.erase(entry);
    }
    for (auto entry = retired_textures_.begin(); entry != retired_textures_.end();)
    {
        if (entry->timeline_value > completed_value)
        {
            ++entry;
            continue;
        }
        destroy_texture_resource(entry->resource);
        entry = retired_textures_.erase(entry);
    }
    sampled_image_ledger_.collect_retired(completed_value);
}

void VulkanCore::destroy_sampled_image_staging() noexcept
{
    for (auto& chunk : sampled_image_staging_chunks_)
    {
        if (chunk.mapped)
            memory_allocator_.unmap(chunk.memory);
        if (chunk.buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, chunk.buffer, nullptr);
        if (chunk.memory != VK_NULL_HANDLE)
            memory_allocator_.free(chunk.memory);
    }
    sampled_image_staging_chunks_.clear();
    sampled_image_staging_layout_.truncate(0);
}

void VulkanCore::destroy_sampled_image_streaming_resources() noexcept
{
    pending_texture_uploads_.clear();
    for (auto& batch : submitted_texture_uploads_)
    {
        for (auto& upload : batch.uploads)
        {
            if (upload.view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, upload.view, nullptr);
            if (upload.image != VK_NULL_HANDLE)
                vkDestroyImage(device_, upload.image, nullptr);
            if (upload.memory != VK_NULL_HANDLE)
                memory_allocator_.free(upload.memory);
        }
        if (batch.command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, sampled_image_command_pool_, 1, &batch.command);
    }
    submitted_texture_uploads_.clear();
    for (auto& retired : retired_textures_)
        destroy_texture_resource(retired.resource);
    retired_textures_.clear();
    for (auto& retired : retired_texture_descriptor_sets_)
    {
        if (!retired.sets.empty() && descriptor_pool_ != VK_NULL_HANDLE)
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(retired.sets.size()), retired.sets.data());
    }
    retired_texture_descriptor_sets_.clear();
    destroy_sampled_image_staging();
    sampled_image_ledger_ = R5SampledImageStreamingLedger{};
    if (graphics_timeline_ != VK_NULL_HANDLE)
        vkDestroySemaphore(device_, graphics_timeline_, nullptr);
    graphics_timeline_ = VK_NULL_HANDLE;
    if (sampled_image_command_pool_ != VK_NULL_HANDLE)
        vkDestroyCommandPool(device_, sampled_image_command_pool_, nullptr);
    sampled_image_command_pool_ = VK_NULL_HANDLE;
    next_graphics_timeline_value_ = 1;
    last_graphics_timeline_value_ = 0;
}

bool VulkanCore::process_sampled_image_streaming() noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (graphics_timeline_ == VK_NULL_HANDLE)
        return false;
    if (upload_device_lost_.load(std::memory_order_acquire))
    {
        fail("R5 sampled-image upload worker", VK_ERROR_DEVICE_LOST,
            "The device was lost during a texture upload");
        return false;
    }
    std::uint64_t completed_value = 0;
    if (!check(vkGetSemaphoreCounterValue(device_, graphics_timeline_,
            &completed_value), "vkGetSemaphoreCounterValue(R5 graphics timeline)"))
        return false;
    if (!publish_completed_sampled_image_uploads(completed_value))
        return false;
    // The upload worker reports a failure only to the ledger.
    for (std::uint32_t slot = 0; slot != textures_.size(); ++slot)
    {
        TextureResource& texture = textures_[slot];
        if (!texture.loading)
            continue;
        const auto* state = sampled_image_ledger_.entry({slot, texture.generation});
        texture.loading = state && state->residency != R5SampledImageResidency::Failed;
    }
    collect_retired_sampled_images(completed_value);
    sampled_image_streaming_wake_.notify_one();
    return true;
}

void VulkanCore::sampled_image_upload_worker() noexcept
{
    profiler::name_thread("R5 tex upload");
    std::unique_lock streaming_lock(sampled_image_streaming_mutex_);
    for (;;)
    {
        sampled_image_streaming_wake_.wait(streaming_lock, [this]
        {
            return sampled_image_upload_stop_ || !pending_texture_uploads_.empty();
        });
        if (sampled_image_upload_stop_)
            return;

        std::uint64_t completed_value = 0;
        const VkResult counter_result = vkGetSemaphoreCounterValue(
            device_, graphics_timeline_, &completed_value);
        if (!check_upload(counter_result,
                "vkGetSemaphoreCounterValue(R5 sampled-image worker)"))
        {
            sampled_image_upload_stop_ = true;
            return;
        }
        const std::size_t in_flight = static_cast<std::size_t>(std::count_if(
            submitted_texture_uploads_.begin(), submitted_texture_uploads_.end(),
            [completed_value](const SampledImageUploadBatch& batch)
            { return batch.timeline_value > completed_value; }));
        if (in_flight >= 2)
        {
            sampled_image_streaming_wake_.wait_for(streaming_lock,
                std::chrono::milliseconds(2));
            continue;
        }
        // A failed batch leaves its textures on their fallback. Only a lost
        // device makes later batches pointless.
        submit_sampled_image_uploads(completed_value, streaming_lock);
        if (upload_device_lost_.load(std::memory_order_acquire))
        {
            sampled_image_upload_stop_ = true;
            return;
        }
    }
}

void VulkanCore::stop_sampled_image_upload_worker() noexcept
{
    {
        std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
        sampled_image_upload_stop_ = true;
    }
    sampled_image_streaming_wake_.notify_all();
    if (sampled_image_upload_thread_.joinable())
        sampled_image_upload_thread_.join();
}

void VulkanCore::destroy_texture_resource(TextureResource& texture) noexcept
{
    if (device_ != VK_NULL_HANDLE && texture.descriptor_set != VK_NULL_HANDLE && descriptor_pool_ != VK_NULL_HANDLE)
        vkFreeDescriptorSets(device_, descriptor_pool_, 1, &texture.descriptor_set);
    if (device_ != VK_NULL_HANDLE &&
        texture.ui_descriptor_set != VK_NULL_HANDLE &&
        descriptor_pool_ != VK_NULL_HANDLE)
        vkFreeDescriptorSets(
            device_, descriptor_pool_, 1, &texture.ui_descriptor_set);
    if (device_ != VK_NULL_HANDLE && texture.owns_image && texture.view != VK_NULL_HANDLE)
        vkDestroyImageView(device_, texture.view, nullptr);
    if (device_ != VK_NULL_HANDLE && texture.owns_image && texture.image != VK_NULL_HANDLE)
        vkDestroyImage(device_, texture.image, nullptr);
    if (device_ != VK_NULL_HANDLE && texture.owns_image && texture.memory != VK_NULL_HANDLE)
        memory_allocator_.free(texture.memory);
    texture.descriptor_set = VK_NULL_HANDLE;
    texture.ui_descriptor_set = VK_NULL_HANDLE;
    texture.view = VK_NULL_HANDLE;
    texture.image = VK_NULL_HANDLE;
    texture.memory = VK_NULL_HANDLE;
    texture.info = {};
    texture.gameplay_descriptor_generation = 0;
    texture.gameplay_descriptor_binding = 0;
    texture.gameplay_descriptor_index =
        std::numeric_limits<std::uint32_t>::max();
    texture.material_ref_count = 0;
    texture.reduced_mips = 0;
    texture.resident = false;
    texture.loading = false;
    texture.owns_image = false;
    texture.occupied = false;
}

bool VulkanCore::destroy_sampled_image(TextureHandle handle) noexcept
{
    std::lock_guard streaming_lock(sampled_image_streaming_mutex_);
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= textures_.size() || frame_acquired_ || device_ == VK_NULL_HANDLE)
        return false;
    TextureResource& texture = textures_[handle.slot];
    if (!texture.occupied || texture.generation != handle.generation || texture.material_ref_count != 0)
        return false;
    if (render_graph_layouts_)
    {
        if (texture.gameplay_descriptor_index !=
                std::numeric_limits<std::uint32_t>::max())
        {
            const R5RenderGraphBindlessSlot slot = {
                texture.gameplay_descriptor_generation,
                texture.gameplay_descriptor_binding,
                texture.gameplay_descriptor_index,
                R5SpirvDescriptorKind::SampledImage,
            };
            std::string diagnostics;
            if (!render_graph_layouts_->release_material_slot_if_current(
                    slot, diagnostics))
            {
                emit(DiagnosticSeverity::Error,
                    "release gameplay texture slot",
                    VK_ERROR_INITIALIZATION_FAILED, "%s",
                    diagnostics.c_str());
                return false;
            }
        }
    }
    try
    {
        retired_textures_.reserve(retired_textures_.size() + 1);
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "destroy_sampled_image",
            VK_ERROR_OUT_OF_HOST_MEMORY,
            "Could not reserve deferred sampled-image retirement state");
        return false;
    }
    const R5SampledImageTicket ticket = {handle.slot, handle.generation};
    if (!sampled_image_ledger_.retire(ticket, last_graphics_timeline_value_))
        return false;
    RetiredTextureResource retired;
    retired.resource = std::move(texture);
    retired.timeline_value = last_graphics_timeline_value_;
    retired_textures_.push_back(std::move(retired));
    texture = {};
    texture.generation = handle.generation;
    return true;
}

bool VulkanCore::sampled_image_info(TextureHandle handle, SampledImageInfo& info) const noexcept
{
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ || handle.slot >= textures_.size())
        return false;
    const TextureResource& texture = textures_[handle.slot];
    if (!texture.occupied || texture.generation != handle.generation)
        return false;
    info = texture.info;
    return true;
}

bool VulkanCore::set_texture_filter(float anisotropy, float mip_bias) noexcept
{
    const float limit = physical_device_properties_.limits.maxSamplerLodBias;
    anisotropy = detail::select_base_sampler_anisotropy(base_sampler_anisotropy_enabled_,
        physical_device_properties_.limits.maxSamplerAnisotropy, anisotropy);
    mip_bias = std::clamp(mip_bias, -limit, limit);
    const auto find = [&](float ratio) -> VkSampler {
        const auto known = std::ranges::find_if(texture_samplers_, [&](const TextureSampler& entry) {
            return entry.anisotropy == ratio && entry.mip_bias == mip_bias;
        });
        if (known != texture_samplers_.end())
            return known->sampler;
        TextureSampler entry = {ratio, mip_bias};
        const VkSamplerCreateInfo info = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .magFilter = VK_FILTER_LINEAR,
            .minFilter = VK_FILTER_LINEAR,
            .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT,
            .mipLodBias = mip_bias,
            .anisotropyEnable = ratio > 1.f ? VK_TRUE : VK_FALSE,
            .maxAnisotropy = ratio,
            .maxLod = VK_LOD_CLAMP_NONE,
        };
        if (!check(vkCreateSampler(device_, &info, nullptr, &entry.sampler),
                "vkCreateSampler(wrap)"))
            return VK_NULL_HANDLE;
        texture_samplers_.push_back(entry);
        return entry.sampler;
    };
    const VkSampler wrap = find(anisotropy);
    const VkSampler linear = find(1.f);
    if (wrap == VK_NULL_HANDLE || linear == VK_NULL_HANDLE)
        return false;
    // The bias changes both.
    linear_sampler_ = linear;
    return std::exchange(wrap_sampler_, wrap) != wrap;
}

bool VulkanCore::set_sun_shadow_sizes(const std::array<std::uint32_t, 3>& sizes) noexcept
{
    std::array<std::uint32_t, 3> supported = sizes;
    for (std::uint32_t& size : supported)
        size = std::min(size, physical_device_properties_.limits.maxImageDimension2D);
    return std::exchange(sun_shadow_sizes_, supported) != supported;
}

bool VulkanCore::set_render_scale(std::uint32_t percent) noexcept
{
    percent = std::clamp(percent, 1U, 100U);
    return std::exchange(render_scale_, percent) != percent;
}

bool VulkanCore::sampled_image_ready(TextureHandle handle) const noexcept
{
    return valid_handle_value(handle) && handle.owner == resource_owner_ &&
        handle.slot < textures_.size() && textures_[handle.slot].occupied &&
        textures_[handle.slot].generation == handle.generation &&
        textures_[handle.slot].resident;
}

bool VulkanCore::sampled_image_loading(TextureHandle handle) const noexcept
{
    return valid_handle_value(handle) && handle.owner == resource_owner_ &&
        handle.slot < textures_.size() && textures_[handle.slot].occupied &&
        textures_[handle.slot].generation == handle.generation &&
        textures_[handle.slot].loading;
}

bool VulkanCore::sampled_images_loading() const noexcept
{
    return std::ranges::any_of(textures_,
        [](const auto& texture) { return texture.occupied && texture.loading; });
}

SampledOpaqueMaterialHandle VulkanCore::create_sampled_opaque_material(
    TextureHandle texture_handle, TextureHandle lightmap_handle,
    R4MaterialRecipe recipe,
    const R4MaterialTextures& surface_textures,
    const R4SurfaceLighting& lighting) noexcept
{
    if (!initialized_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(texture_handle) || texture_handle.owner != resource_owner_ ||
        texture_handle.slot >= textures_.size())
        return {};
    TextureResource& texture = textures_[texture_handle.slot];
    if (!texture.occupied || texture.generation != texture_handle.generation ||
        texture.descriptor_set == VK_NULL_HANDLE ||
        texture.image == VK_NULL_HANDLE || texture.view == VK_NULL_HANDLE ||
        texture.info.width == 0 || texture.info.height == 0 ||
        texture.info.array_layers != 1 || texture.info.cube ||
        texture.material_ref_count == std::numeric_limits<std::uint32_t>::max())
      return {};

    for (std::size_t index = 0; index < surface_textures.handles.size(); ++index)
    {
        const TextureHandle handle = surface_textures.handles[index];
        if (!valid_handle_value(handle) && recipe != R4MaterialRecipe::Terrain)
            continue;
        if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
            handle.slot >= textures_.size())
            return {};
        const TextureResource& surface_texture = textures_[handle.slot];
        if (!surface_texture.occupied ||
            surface_texture.generation != handle.generation ||
            surface_texture.image == VK_NULL_HANDLE ||
            surface_texture.view == VK_NULL_HANDLE)
            return {};
        std::uint32_t reference_count = 1;
        for (std::size_t previous = 0; previous < index; ++previous)
        {
            if (surface_textures.handles[previous] == handle)
                ++reference_count;
        }
        if (surface_texture.material_ref_count >
            std::numeric_limits<std::uint32_t>::max() - reference_count)
            return {};
    }

    SampledOpaqueMaterialResource resource;
    resource.texture = texture_handle;
    resource.surface_textures = surface_textures;
    resource.recipe = recipe;
    resource.lighting = lighting;
    resource.descriptor_set = texture.descriptor_set;
    if (valid_handle_value(lightmap_handle))
    {
        if (lightmap_handle.owner != resource_owner_ || lightmap_handle.slot >= textures_.size())
            return {};
        TextureResource& lightmap = textures_[lightmap_handle.slot];
        if (!lightmap.occupied ||
            lightmap.generation != lightmap_handle.generation ||
            lightmap.image == VK_NULL_HANDLE ||
            lightmap.view == VK_NULL_HANDLE ||
            lightmap.material_ref_count ==
                std::numeric_limits<std::uint32_t>::max())
          return {};
        resource.lightmap = lightmap_handle;
    }
    resource.occupied = true;
    for (std::uint32_t slot = 0; slot < sampled_opaque_materials_.size(); ++slot)
    {
        if (sampled_opaque_materials_[slot].occupied)
            continue;
        resource.generation = sampled_opaque_materials_[slot].generation == 0
                                  ? 1
                                  : sampled_opaque_materials_[slot].generation;
        sampled_opaque_materials_[slot] = resource;
        ++texture.material_ref_count;
        if (valid_handle_value(resource.lightmap))
            ++textures_[resource.lightmap.slot].material_ref_count;
        for (const TextureHandle handle : resource.surface_textures.handles)
        {
            if (valid_handle_value(handle))
                ++textures_[handle.slot].material_ref_count;
        }
        return { resource_owner_, slot, resource.generation };
    }
    if (sampled_opaque_materials_.size() >= SampledOpaqueMaterialHandle::InvalidSlot)
        return {};
    try
    {
        sampled_opaque_materials_.push_back(resource);
    }
    catch (...)
    {
        return {};
    }
    ++texture.material_ref_count;
    if (valid_handle_value(resource.lightmap))
        ++textures_[resource.lightmap.slot].material_ref_count;
    for (const TextureHandle handle : resource.surface_textures.handles)
    {
        if (valid_handle_value(handle))
            ++textures_[handle.slot].material_ref_count;
    }
    return { resource_owner_, static_cast<std::uint32_t>(sampled_opaque_materials_.size() - 1),
        sampled_opaque_materials_.back().generation };
}

bool VulkanCore::destroy_sampled_opaque_material(SampledOpaqueMaterialHandle handle) noexcept
{
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= sampled_opaque_materials_.size() || frame_acquired_ || device_ == VK_NULL_HANDLE)
        return false;
    SampledOpaqueMaterialResource& material = sampled_opaque_materials_[handle.slot];
    if (!material.occupied || material.generation != handle.generation || material.retain_count != 0 ||
        !valid_handle_value(material.texture) || material.texture.owner != resource_owner_ ||
        material.texture.slot >= textures_.size())
        return false;
    TextureResource& texture = textures_[material.texture.slot];
    if (!texture.occupied || texture.generation != material.texture.generation ||
        texture.descriptor_set != material.descriptor_set || texture.material_ref_count == 0)
        return false;
    for (const TextureHandle handle : material.surface_textures.handles)
    {
        if (!valid_handle_value(handle))
            continue;
        if (handle.owner != resource_owner_ || handle.slot >= textures_.size())
            return false;
        const TextureResource& surface_texture = textures_[handle.slot];
        if (!surface_texture.occupied ||
            surface_texture.generation != handle.generation ||
            surface_texture.material_ref_count == 0)
            return false;
    }
    if (valid_handle_value(material.lightmap))
    {
        if (material.lightmap.owner != resource_owner_ ||
            material.lightmap.slot >= textures_.size())
            return false;
        TextureResource& lightmap = textures_[material.lightmap.slot];
        if (!lightmap.occupied || lightmap.generation != material.lightmap.generation ||
            lightmap.material_ref_count == 0)
            return false;
        --lightmap.material_ref_count;
    }
    for (const TextureHandle handle : material.surface_textures.handles)
    {
        if (valid_handle_value(handle))
            --textures_[handle.slot].material_ref_count;
    }
    --texture.material_ref_count;
    material.texture = {};
    material.lightmap = {};
    material.surface_textures = {};
    material.descriptor_set = VK_NULL_HANDLE;
    material.retain_count = 0;
    material.occupied = false;
    if (++material.generation == 0)
        material.generation = 1;
    return true;
}

bool VulkanCore::retain_sampled_opaque_material(SampledOpaqueMaterialHandle handle) noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= sampled_opaque_materials_.size())
    {
        return false;
    }
    SampledOpaqueMaterialResource& material = sampled_opaque_materials_[handle.slot];
    if (!material.occupied || material.generation != handle.generation ||
        material.retain_count == std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }
    ++material.retain_count;
    return true;
}

bool VulkanCore::release_sampled_opaque_material(SampledOpaqueMaterialHandle handle) noexcept
{
    if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= sampled_opaque_materials_.size())
    {
        return false;
    }
    SampledOpaqueMaterialResource& material = sampled_opaque_materials_[handle.slot];
    if (!material.occupied || material.generation != handle.generation || material.retain_count == 0)
        return false;
    --material.retain_count;
    return true;
}

bool VulkanCore::sampled_opaque_material_texture(SampledOpaqueMaterialHandle handle,
    TextureHandle& texture) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(handle) || handle.owner != resource_owner_ ||
        handle.slot >= sampled_opaque_materials_.size())
    {
        return false;
    }
    const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[handle.slot];
    if (!material.occupied || material.generation != handle.generation ||
        !valid_handle_value(material.texture) || material.texture.owner != resource_owner_ ||
        material.texture.slot >= textures_.size())
    {
        return false;
    }
    const TextureResource& resource = textures_[material.texture.slot];
    if (!resource.occupied || resource.generation != material.texture.generation ||
        resource.descriptor_set != material.descriptor_set)
    {
        return false;
    }
    texture = material.texture;
    return true;
}

bool VulkanCore::allocate_dynamic_upload(VkDeviceSize vertex_size, VkDeviceSize index_size,
    DynamicUploadChunk*& selected, VkDeviceSize& vertex_offset, VkDeviceSize& index_offset) noexcept
{
    DynamicUploadFrame& frame = dynamic_uploads_[frame_index_];
    const VkDeviceSize atom = physical_device_properties_.limits.nonCoherentAtomSize;
    const VkDeviceSize allocation_alignment = std::max<VkDeviceSize>(4, atom);
    for (DynamicUploadChunk& chunk : frame.chunks)
    {
        const VkDeviceSize alignment = (chunk.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ?
            4u : allocation_alignment;
        const VkDeviceSize vertex = align_up_saturated(chunk.used, alignment);
        if (vertex > chunk.capacity || vertex_size > chunk.capacity - vertex)
            continue;
        const VkDeviceSize index = align_up_saturated(vertex + vertex_size, 4);
        if (index <= chunk.capacity && index_size <= chunk.capacity - index)
        {
            selected = &chunk;
            vertex_offset = vertex;
            index_offset = index;
            chunk.used = index + index_size;
            return true;
        }
    }

    const VkDeviceSize aligned_vertex_size = align_up_saturated(vertex_size, allocation_alignment);
    if (aligned_vertex_size == std::numeric_limits<VkDeviceSize>::max() ||
        index_size > std::numeric_limits<VkDeviceSize>::max() - aligned_vertex_size)
    {
        emit(DiagnosticSeverity::Error, "allocate_dynamic_upload", VK_ERROR_OUT_OF_DEVICE_MEMORY,
            "R5 dynamic upload size exceeds Vulkan device-size limits");
        return false;
    }
    const VkDeviceSize required_size = aligned_vertex_size + index_size;
    const VkDeviceSize capacity = align_up_saturated(std::max(DynamicUploadChunkSize, required_size), allocation_alignment);
    if (capacity == std::numeric_limits<VkDeviceSize>::max())
    {
        emit(DiagnosticSeverity::Error, "allocate_dynamic_upload", VK_ERROR_OUT_OF_DEVICE_MEMORY,
            "R5 dynamic upload capacity exceeds Vulkan device-size limits");
        return false;
    }
    DynamicUploadChunk chunk;
    VkBufferCreateInfo buffer_info = {
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = capacity,
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                 VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
    };
    if (!check(vkCreateBuffer(device_, &buffer_info, nullptr, &chunk.buffer), "vkCreateBuffer(ui upload)"))
        return false;
    if (!check(memory_allocator_.allocate_for_buffer(chunk.buffer,
            R5VulkanMemoryUsage::Upload, "ui upload", chunk.memory),
            "VMA allocate(ui upload)") ||
        !check(memory_allocator_.map(chunk.memory, &chunk.mapped),
            "vmaMapMemory(ui upload)"))
    {
        vkDestroyBuffer(device_, chunk.buffer, nullptr);
        if (chunk.memory != VK_NULL_HANDLE)
            memory_allocator_.free(chunk.memory);
        return false;
    }
    chunk.properties = chunk.memory.properties;
    chunk.capacity = capacity;
    try
    {
        frame.chunks.push_back(chunk);
    }
    catch (...)
    {
        memory_allocator_.unmap(chunk.memory);
        vkDestroyBuffer(device_, chunk.buffer, nullptr);
        memory_allocator_.free(chunk.memory);
        emit(DiagnosticSeverity::Error, "allocate_dynamic_upload", VK_ERROR_OUT_OF_HOST_MEMORY,
            "Host memory allocation failed while retaining a dynamic upload chunk");
        return false;
    }
    selected = &frame.chunks.back();
    const VkDeviceSize alignment = (selected->properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) ?
        4u : allocation_alignment;
    vertex_offset = 0;
    index_offset = align_up_saturated(vertex_size, alignment);
    selected->used = index_offset + index_size;
    return true;
}

bool VulkanCore::flush_dynamic_upload(const DynamicUploadChunk& chunk,
    VkDeviceSize offset, VkDeviceSize size) noexcept
{
    if (chunk.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
        return true;
    if (offset > chunk.capacity || size > chunk.capacity - offset)
        return false;
    return check(memory_allocator_.flush(chunk.memory, offset, size),
        "vmaFlushAllocation(ui upload)");
}

void VulkanCore::reset_dynamic_upload(std::uint32_t frame) noexcept
{
    DynamicUploadFrame& upload = dynamic_uploads_[frame];
    ui_draw_packets_[frame].clear();
    captured_ui_packets_[frame].clear();
    copies_ui_ = std::exchange(ui_captured_, false);
    ui_copies_ = {};
    VkDeviceSize used = 0;
    VkDeviceSize capacity = 0;
    for (DynamicUploadChunk& chunk : upload.chunks)
    {
        used += chunk.used;
        capacity += chunk.capacity;
        chunk.used = 0;
    }
    if (used != 0)
    {
        ++dynamic_upload_reset_count_;
        if (dynamic_upload_reset_count_ <= 16 || (dynamic_upload_reset_count_ & 7u) == 0)
        {
            emit(DiagnosticSeverity::Info, "dynamic upload", VK_SUCCESS,
                "frame reset=%llu slot=%u chunks=%zu used_mb=%llu capacity_mb=%llu",
                static_cast<unsigned long long>(dynamic_upload_reset_count_), frame, upload.chunks.size(),
                static_cast<unsigned long long>(used / (1024 * 1024)),
                static_cast<unsigned long long>(capacity / (1024 * 1024)));
        }
    }
}

void VulkanCore::destroy_dynamic_upload() noexcept
{
    for (DynamicUploadFrame& frame : dynamic_uploads_)
    {
        for (DynamicUploadChunk& chunk : frame.chunks)
        {
            if (device_ != VK_NULL_HANDLE && chunk.mapped)
                memory_allocator_.unmap(chunk.memory);
            if (device_ != VK_NULL_HANDLE && chunk.buffer != VK_NULL_HANDLE)
                vkDestroyBuffer(device_, chunk.buffer, nullptr);
            if (device_ != VK_NULL_HANDLE && chunk.memory != VK_NULL_HANDLE)
                memory_allocator_.free(chunk.memory);
        }
        frame.chunks.clear();
    }
}

UiPipelineHandle VulkanCore::bootstrap_ui_pipeline(UiTopology topology) const noexcept
{
    const std::size_t slot = detail::ui_topology_class_index(topology);
    if (slot >= ui_pipelines_.size())
        return {};
    const UiPipelineResource& resource = ui_pipelines_[slot];
    if (!resource.occupied || resource.pipeline == VK_NULL_HANDLE ||
        resource.topology_class != detail::ui_topology_class(topology))
        return {};
    return { static_cast<std::uint32_t>(slot), resource.generation };
}

bool VulkanCore::record_ui_draw(const UiDraw& draw) noexcept
{
    if (!queue_ui_draw(draw, ui_draw_packets_[frame_index_]))
        return false;
    if (!copies_ui_)
        return true;
    try
    {
        ui_copies_.vertices.insert(
            ui_copies_.vertices.end(), draw.vertices, draw.vertices + draw.vertex_count);
        ui_copies_.indices.insert(
            ui_copies_.indices.end(), draw.indices, draw.indices + draw.index_count);
        ui_copies_.draws.push_back(draw);
    }
    catch (...)
    {
        copies_ui_ = false;
    }
    return true;
}

void VulkanCore::capture_ui() noexcept
{
    captured_ui_packets_[frame_index_].swap(ui_draw_packets_[frame_index_]);
    if (std::exchange(copies_ui_, false))
        captured_ui_ = std::exchange(ui_copies_, {});
    ui_captured_ = true;
}

void VulkanCore::replay_captured_ui() noexcept
{
    std::vector<UiDrawPacket>& packets = captured_ui_packets_[frame_index_];
    if (ui_captured_ || !packets.empty())
        return;
    const VertexTL* vertices = captured_ui_.vertices.data();
    const std::uint32_t* indices = captured_ui_.indices.data();
    for (UiDraw draw : captured_ui_.draws)
    {
        draw.vertices = std::exchange(vertices, vertices + draw.vertex_count);
        draw.indices = std::exchange(indices, indices + draw.index_count);
        // A draw whose texture is gone is left out.
        queue_ui_draw(draw, packets);
    }
}

bool VulkanCore::queue_ui_draw(
    const UiDraw& draw, std::vector<UiDrawPacket>& packets) noexcept
{
    if (!frame_acquired_ || !valid(validate_ui_draw(draw)) ||
        draw.texture.owner != resource_owner_ || draw.texture.slot >= textures_.size() ||
        draw.pipeline.slot >= ui_pipelines_.size())
        return false;
    const TextureResource& texture = textures_[draw.texture.slot];
    const UiPipelineResource& pipeline = ui_pipelines_[draw.pipeline.slot];
    if (!texture.occupied || texture.generation != draw.texture.generation ||
        texture.ui_descriptor_set == VK_NULL_HANDLE ||
        !pipeline.occupied || pipeline.generation != draw.pipeline.generation ||
        pipeline.topology_class != detail::ui_topology_class(draw.topology) ||
        pipeline.pipeline == VK_NULL_HANDLE)
        return false;
    if (texture.loading)
        return true;
    const std::int64_t left = std::max<std::int64_t>(0, draw.scissor.x);
    const std::int64_t top = std::max<std::int64_t>(0, draw.scissor.y);
    const std::int64_t right = std::min<std::int64_t>(swapchain_extent_.width,
        static_cast<std::int64_t>(draw.scissor.x) + draw.scissor.width);
    const std::int64_t bottom = std::min<std::int64_t>(swapchain_extent_.height,
        static_cast<std::int64_t>(draw.scissor.y) + draw.scissor.height);
    // Nothing to see, for example in a bar that is almost empty.
    if (right <= left || bottom <= top)
        return true;

    const VkDeviceSize vertex_size = draw.vertex_count * sizeof(VertexTL);
    const VkDeviceSize index_size = draw.index_count * sizeof(std::uint32_t);
    DynamicUploadChunk* chunk = nullptr;
    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    if (!allocate_dynamic_upload(vertex_size, index_size, chunk, vertex_offset, index_offset))
        return false;
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + vertex_offset, draw.vertices,
        static_cast<std::size_t>(vertex_size));
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + index_offset, draw.indices,
        static_cast<std::size_t>(index_size));
    if (!flush_dynamic_upload(*chunk, vertex_offset, index_offset + index_size - vertex_offset))
        return false;

    const VkRect2D scissor = {
        .offset = {
            .x = static_cast<std::int32_t>(left),
                   .y = static_cast<std::int32_t>(top)},
        .extent = {
            .width = static_cast<std::uint32_t>(right - left),
                   .height = static_cast<std::uint32_t>(bottom - top)}};
    const VkPipelineLayout layout = shader_program_provider_ ?
        ui_pipeline_layout_ : pipeline_layout_;
    const VkDescriptorSet descriptor_set = shader_program_provider_ ?
        texture.ui_descriptor_set : texture.descriptor_set;
    try
    {
        packets.push_back({pipeline.pipeline, layout,
            descriptor_set, chunk->buffer, vertex_offset, index_offset,
            scissor, draw.topology,
            static_cast<std::uint32_t>(draw.index_count),
            !shader_program_provider_});
    }
    catch (...)
    {
        emit(DiagnosticSeverity::Error, "record_ui_draw",
            VK_ERROR_OUT_OF_HOST_MEMORY,
            "Host memory allocation failed while queuing a UI draw packet");
        return false;
    }
    return true;
}

bool VulkanCore::record_ui_packets(
    VkCommandBuffer command, const std::vector<UiDrawPacket>& packets)
{
    for (const UiDrawPacket& packet : packets)
    {
        vkCmdBindPipeline(
            command, VK_PIPELINE_BIND_POINT_GRAPHICS, packet.pipeline);
        vkCmdSetPrimitiveTopology(command, vk_topology(packet.topology));
        vkCmdSetScissor(command, 0, 1, &packet.scissor);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
            packet.pipeline_layout, 0, 1, &packet.descriptor_set, 0, nullptr);
        vkCmdBindVertexBuffers(
            command, 0, 1, &packet.buffer, &packet.vertex_offset);
        vkCmdBindIndexBuffer(
            command, packet.buffer, packet.index_offset, VK_INDEX_TYPE_UINT32);
        if (packet.push_bootstrap_transform)
        {
            const std::array<float, 4> transform = {
                2.0f / swapchain_extent_.width,
                2.0f / swapchain_extent_.height,
                -1.0f,
                -1.0f,
            };
            vkCmdPushConstants(command, packet.pipeline_layout,
                VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(transform),
                transform.data());
        }
        vkCmdDrawIndexed(command, packet.index_count, 1, 0, 0, 0);
    }
    return !validation_failed_.load(std::memory_order_relaxed);
}

namespace
{
bool r5_stream_has_work(const R5GameplaySceneSnapshot& scene, R5OrderedStream stream,
    R5RenderGraphGraphicsOperation operation)
{
    if (stream == R5OrderedStream::None)
        return true;
    // This pass does not draw the water, but copies the picture under it.
    if (stream == R5OrderedStream::Water && operation == R5RenderGraphGraphicsOperation::DrawProcedural)
        return scene.water_source[2] > 0.f;
    const R5DrawRange range = r5_stream_draws(scene.draws, stream);
    // The pass that moves the image also draws the visor.
    return range.first != range.end ||
        (stream == R5OrderedStream::Distortion && scene.frame.visor[0] > 0.f);
}
} // namespace

bool VulkanCore::pass_runs(
    const R5RenderGraphVulkanLayoutGeneration& graph, std::string_view node) const
{
    if (r5_pass_is_off(node, gameplay_scene_.frame, gameplay_scene_.sun_shadow))
        return false;
    if (node == R5ScaledSceneNode && graph.resource_plan.scene_extent == R5RenderGraphExtent2D{})
        return false;
    // Then the maps stay as they are.
    if ((node == "gameplay_rain_cull" || node == "gameplay_rain_occlusion") &&
        !gameplay_scene_.draws_drop_map)
        return false;
    if ((node == "gameplay_wet_cull" || node == "gameplay_wet_occlusion") && !gameplay_scene_.wet_cell)
        return false;
    const auto& compute_nodes = graph.vulkan_rendering_plan.compute_nodes;
    if (const auto compute = std::ranges::find(compute_nodes, node,
            &R5RenderGraphVulkanComputeNodePlan::node_id); compute != compute_nodes.end())
    {
        if (compute->work == R5RenderGraphComputeWork::SkinBatches)
            return !skin_batches_.empty();
        return compute->work == R5RenderGraphComputeWork::FrameTiles || compute->element_count != 0U ||
            r5_stream_draws(gameplay_scene_.draws, R5OrderedStream::None).end != 0U;
    }
    const auto& graphics_nodes = graph.vulkan_rendering_plan.nodes;
    const auto graphics = std::ranges::find(
        graphics_nodes, node, &R5RenderGraphVulkanGraphicsNodePlan::node_id);
    if (graphics == graphics_nodes.end())
        return true;
    // It must still clear its images.
    if (std::ranges::any_of(graphics->color_attachments, [](const auto& attachment) {
            return attachment.load_operation == VK_ATTACHMENT_LOAD_OP_CLEAR; }) ||
        (graphics->depth_attachment &&
            graphics->depth_attachment->load_operation == VK_ATTACHMENT_LOAD_OP_CLEAR))
        return true;
    if (graphics->operation == R5RenderGraphGraphicsOperation::DrawInstanced)
        return !gameplay_scene_.grass_batches.empty();
    return has_commands(graph, node) && r5_stream_has_work(gameplay_scene_, graphics->ordered_stream, graphics->operation);
}

bool VulkanCore::has_commands(
    const R5RenderGraphVulkanLayoutGeneration& graph, std::string_view node) const
{
    const auto& nodes = graph.vulkan_rendering_plan.nodes;
    const auto found = std::ranges::find(nodes, node, &R5RenderGraphVulkanGraphicsNodePlan::node_id);
    if (found == nodes.end() ||
        (found->operation != R5RenderGraphGraphicsOperation::DrawIndirect &&
            found->operation != R5RenderGraphGraphicsOperation::DrawIndexedIndirect))
        return true;
    const std::string_view source = found->work_source;
    return pass_runs(graph, source.substr(0, source.find('.')));
}

bool VulkanCore::record_render_graph(VkCommandBuffer command)
{
    XRAY_PROFILER_ZONE("R5 record graph");
    const auto setup_begin = std::chrono::steady_clock::now();
    const R5RenderGraphVulkanLayoutGeneration* generation =
        render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
    const auto& present_images =
        frame_resources_.images(R5FrameResource::FinalSdr);
    const auto& present_views =
        frame_resources_.views(R5FrameResource::FinalSdr);
    if (!generation || image_index_ >= present_images.size() ||
        image_index_ >= present_views.size())
    {
        return false;
    }
    std::string arena_diagnostics;
    const GameplayUploadFrame& upload = gameplay_uploads_[frame_index_];
    if (!canonical_geometry_arena_.record_pending(command, frame_index_, upload.buffer,
            upload.indices_offset, arena_diagnostics))
    {
        emit(DiagnosticSeverity::Error, "canonical geometry upload",
            VK_ERROR_UNKNOWN, "%s", arena_diagnostics.c_str());
        return false;
    }

    const auto present_plan = std::ranges::find_if(
        generation->resource_plan.images, [](const auto& image) {
            return image.format == R5RenderGraphImageFormat::ExternalPresent;
        });
    if (present_plan == generation->resource_plan.images.end())
        return false;
    const auto environment_external =
        [this](std::string_view source, TextureHandle handle, bool cube, bool array = false)
    {
        R5RenderGraphExternalImage image{source,
            cube ? neutral_environment_image_ : neutral_light_image_,
            cube ? neutral_environment_view_ :
                array ? neutral_black_array_view_ : neutral_black_view_,
            VK_FORMAT_R8G8B8A8_UNORM};
        if (!valid_handle_value(handle) || handle.owner != resource_owner_ ||
            handle.slot >= textures_.size())
        {
            return image;
        }
        const TextureResource& texture = textures_[handle.slot];
        if (!texture.occupied || texture.generation != handle.generation ||
            texture.info.cube != cube ||
            (cube ? texture.info.array_layers != 6U : (texture.info.array_layers > 1U) != array) ||
            texture.image == VK_NULL_HANDLE || texture.view == VK_NULL_HANDLE)
        {
            return image;
        }
        image.image = texture.image;
        image.view = texture.view;
        image.format = texture_format(texture.info.format);
        return image;
    };
    const std::array external_images = {
        R5RenderGraphExternalImage{present_plan->source,
            present_images[image_index_], present_views[image_index_],
            swapchain_format_},
        environment_external("builtin.environment.sky0",
            gameplay_environment_images_.sky_textures[0], true),
        environment_external("builtin.environment.sky1",
            gameplay_environment_images_.sky_textures[1], true),
        environment_external("builtin.environment.cloud0",
            gameplay_environment_images_.cloud_textures[0], false),
        environment_external("builtin.environment.cloud1",
            gameplay_environment_images_.cloud_textures[1], false),
        environment_external("builtin.environment.environment0",
            gameplay_environment_images_.environment_textures[0], true),
        environment_external("builtin.environment.environment1",
            gameplay_environment_images_.environment_textures[1], true),
        R5RenderGraphExternalImage{"builtin.environment.materialCurves",
            material_lut_image_, material_lut_view_, VK_FORMAT_R8G8_UNORM},
        environment_external("builtin.environment.rain",
            gameplay_environment_images_.rain_texture, false),
        environment_external("builtin.environment.waterNormal",
            gameplay_environment_images_.water_normal, false),
        environment_external("builtin.environment.waterDistortion",
            gameplay_environment_images_.water_distortion, false),
        environment_external("builtin.environment.waterFoam",
            gameplay_environment_images_.water_foam, false),
        environment_external("builtin.environment.sunDisc",
            gameplay_environment_images_.sun_disc, false),
        environment_external("builtin.environment.reflectionWeapon",
            gameplay_environment_images_.reflections[0], true),
        environment_external("builtin.environment.reflectionWindow",
            gameplay_environment_images_.reflections[1], true),
        environment_external("builtin.environment.reflectionCone",
            gameplay_environment_images_.reflections[2], true),
        environment_external("builtin.environment.smaaArea",
            gameplay_environment_images_.smaa_area, false),
        environment_external("builtin.environment.smaaSearch",
            gameplay_environment_images_.smaa_search, false),
        environment_external("builtin.environment.noise",
            gameplay_environment_images_.noise, false),
        environment_external("builtin.environment.waterSplashes",
            gameplay_environment_images_.water_splashes, false, true),
        environment_external("builtin.environment.waterFlow",
            gameplay_environment_images_.water_flow, false),
        environment_external("builtin.environment.colorMap0",
            gameplay_environment_images_.color_maps[0], false),
        environment_external("builtin.environment.colorMap1",
            gameplay_environment_images_.color_maps[1], false),
        environment_external("builtin.environment.visorCracks",
            gameplay_environment_images_.visor_cracks, false),
    };

    std::vector<R5RenderGraphVulkanDescriptorWrite> external_writes;
    for (const R5RenderGraphImageDescriptorPlan& descriptor :
        generation->resource_plan.image_descriptors)
    {
        const auto external = std::ranges::find(
            external_images, descriptor.source,
            &R5RenderGraphExternalImage::source);
        if (external == external_images.end())
            continue;
        R5RenderGraphVulkanDescriptorWrite write;
        write.descriptor_set = descriptor.descriptor_set;
        write.frame_index = frame_index_;
        write.node_id = descriptor.node_id;
        write.binding = descriptor.binding;
        write.kind = descriptor.kind;
        write.image.imageView = external->view;
        write.image.imageLayout =
            descriptor.kind == R5SpirvDescriptorKind::StorageImage ?
            VK_IMAGE_LAYOUT_GENERAL :
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        external_writes.push_back(std::move(write));
    }

    std::string diagnostics;
    if (!render_graph_layouts_->write_active_frame(
            frame_index_, external_writes, diagnostics))
    {
        emit(DiagnosticSeverity::Error, "record_render_graph descriptors",
            VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
        return false;
    }
    std::vector<std::uint8_t> active;
    for (const R5RenderGraphNodeSynchronizationPlan& node : generation->synchronization_plan.nodes)
        active.push_back(idle_passes_ || pass_runs(*generation, node.node_id));
    if (active_passes_.graph != generation->generation || active_passes_.active != active)
    {
        if (!r5_synchronize_active_nodes(*generation->synchronization_plan.uses, active,
                active_passes_.plan, diagnostics))
        {
            emit(DiagnosticSeverity::Error, "record_render_graph",
                VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
            return false;
        }
        active_passes_.plan.version = ++active_passes_.version;
        active_passes_.graph = generation->generation;
        active_passes_.active = std::move(active);
    }
    auto& resolved_graphs = resolved_graphs_[frame_index_];
    if (resolved_graphs.size() < present_images.size())
        resolved_graphs.resize(present_images.size());
    const R5RenderGraphFrameExecution* const resolved = resolved_graphs[image_index_].resolve(
        *generation, active_passes_.plan, frame_index_, external_images,
        gameplay_uploads_[frame_index_].resources, diagnostics);
    if (!resolved)
    {
        emit(DiagnosticSeverity::Error, "record_render_graph",
            VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
        return false;
    }
    const R5RenderGraphFrameExecution& execution = *resolved;
    set_frame_profile_cpu(FrameProfileStage::GraphSetup,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - setup_begin).count());

    FrameProfileSample& profile = frame_profiles_[frame_index_];
    profile.nodes.clear();
    profile.query_count = 0;
    const bool measures_gpu =
        frame_profile_gpu_enabled_ && profile.query_pool != VK_NULL_HANDLE;
    if (measures_gpu)
        vkCmdResetQueryPool(command, profile.query_pool, 0,
            FrameProfileQueryCount);
    if (measures_gpu && !measure_passes_)
        vkCmdWriteTimestamp2(command, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
            profile.query_pool, profile.query_count++);

    const auto record_barriers = [&](std::span<const R5RenderGraphFrameImageBarrier>
                                         barriers,
                                     std::span<const R5RenderGraphFrameBufferBarrier>
                                         buffer_barriers,
                                     const R5RenderGraphMemoryReusePlan& memory_reuse = {}) {
        if (barriers.empty() && buffer_barriers.empty())
            return;
        std::vector<VkImageMemoryBarrier2> images;
        images.reserve(barriers.size());
        for (const R5RenderGraphFrameImageBarrier& barrier : barriers)
        {
            images.push_back({
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                .srcStageMask = barrier.source_stage_mask,
                .srcAccessMask = barrier.source_access_mask,
                .dstStageMask = barrier.destination_stage_mask,
                .dstAccessMask = barrier.destination_access_mask,
                .oldLayout = barrier.old_layout,
                .newLayout = barrier.new_layout,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = barrier.image,
                .subresourceRange = {
                    .aspectMask = barrier.aspect_mask,
                    .levelCount = 1,
                    .layerCount = 1,
                },
            });
        }
        std::vector<VkBufferMemoryBarrier2> buffers;
        buffers.reserve(buffer_barriers.size());
        for (const R5RenderGraphFrameBufferBarrier& barrier : buffer_barriers)
        {
            buffers.push_back({
                .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
                .srcStageMask = barrier.source_stage_mask,
                .srcAccessMask = barrier.source_access_mask,
                .dstStageMask = barrier.destination_stage_mask,
                .dstAccessMask = barrier.destination_access_mask,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .buffer = barrier.buffer,
                .offset = barrier.offset,
                .size = barrier.size,
            });
        }
        const VkMemoryBarrier2 reuse = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            .srcAccessMask = memory_reuse.source_access_mask,
            .dstStageMask = memory_reuse.destination_stage_mask,
            .dstAccessMask = memory_reuse.destination_access_mask,
        };
        const VkDependencyInfo dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .memoryBarrierCount = reuse.dstStageMask != 0 ? 1U : 0U,
            .pMemoryBarriers = &reuse,
            .bufferMemoryBarrierCount =
                static_cast<std::uint32_t>(buffers.size()),
            .pBufferMemoryBarriers = buffers.data(),
            .imageMemoryBarrierCount =
                static_cast<std::uint32_t>(images.size()),
            .pImageMemoryBarriers = images.data(),
        };
        vkCmdPipelineBarrier2(command, &dependency);
    };

    const std::vector<VkBuffer> uncleared_buffers = render_graph_layouts_->take_uncleared_buffers();
    for (const VkBuffer buffer : uncleared_buffers)
        vkCmdFillBuffer(command, buffer, 0, VK_WHOLE_SIZE, 0);
    if (!uncleared_buffers.empty())
    {
        const VkMemoryBarrier2 cleared = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
            .srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT,
            .srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
        const VkDependencyInfo dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .memoryBarrierCount = 1,
            .pMemoryBarriers = &cleared};
        vkCmdPipelineBarrier2(command, &dependency);
    }
    for (const VkImage image : render_graph_layouts_->take_uncleared_images())
    {
        constexpr VkImageSubresourceRange range = {
            VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        VkImageMemoryBarrier2 barrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
            .dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT,
            .dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = range};
        const VkDependencyInfo dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers = &barrier};
        vkCmdPipelineBarrier2(command, &dependency);
        constexpr VkClearDepthStencilValue farthest = {1.f, 0};
        vkCmdClearDepthStencilImage(command, image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &farthest, 1, &range);
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = r5_render_graph_sampled_layout(true);
        vkCmdPipelineBarrier2(command, &dependency);
    }

    // Later images can use the same memory, so each is copied after the last node
    // that draws to it.
    std::vector<std::pair<VkImage, std::size_t>> capture_steps;
    if (capture_requested_)
    {
        for (std::size_t position = 0; position != execution.steps.size(); ++position)
        {
            const R5RenderGraphFrameStep& step = execution.steps[position];
            if (step.kind == R5RenderGraphFrameStepKind::Compute || step.index >= execution.nodes.size())
                continue;
            const auto drawn = [&](const std::string& source, VkImage image) {
                if (!r5_capture_wants_image(source))
                    return;
                const auto found = std::ranges::find(capture_steps, image, &std::pair<VkImage, std::size_t>::first);
                if (found == capture_steps.end())
                    capture_steps.emplace_back(image, position);
                else
                    found->second = position;
            };
            const R5RenderGraphFrameGraphicsNode& node = execution.nodes[step.index];
            for (const R5RenderGraphFrameColorAttachment& color : node.color_attachments)
                drawn(color.source, color.image);
            if (node.depth_attachment && node.depth_attachment->store_operation == VK_ATTACHMENT_STORE_OP_STORE)
                drawn(node.depth_attachment->source, node.depth_attachment->image);
        }
    }
    const auto capture_images = [&](std::size_t position) {
        const R5RenderGraphFrameStep& step = execution.steps[position];
        if (step.kind == R5RenderGraphFrameStepKind::Compute)
            return;
        const R5RenderGraphFrameGraphicsNode& node = execution.nodes[step.index];
        const auto copy = [&](const std::string& source, VkImage image, VkFormat format, VkImageLayout layout) {
            if (!std::ranges::contains(capture_steps, std::pair(image, position)))
                return;
            const auto resource = std::ranges::find(generation->images, source,
                &R5RenderGraphVulkanImageResource::source);
            if (resource != generation->images.end())
            {
                capture_readback_.record(command, memory_allocator_, image, layout,
                    {.source = source, .node = node.node_id, .format = format, .extent = resource->extent});
            }
        };
        for (const R5RenderGraphFrameColorAttachment& color : node.color_attachments)
            copy(color.source, color.image, color.format, color.layout);
        if (node.depth_attachment)
        {
            copy(node.depth_attachment->source, node.depth_attachment->image,
                node.depth_attachment->format, node.depth_attachment->layout);
        }
    };

    // All counters at once, because a clear between two passes makes the GPU run empty. The
    // first barriers of the frame wait for it.
    for (const R5RenderGraphFrameComputeNode& node : execution.compute_nodes)
    {
        for (const R5RenderGraphFrameBufferClear& clear : node.buffer_clears)
            vkCmdFillBuffer(command, clear.buffer, clear.offset, clear.size, clear.value);
    }

    // The render pass that is still open for the next node.
    std::optional<std::uint32_t> open_pass;
    const auto end_pass = [&] {
        if (open_pass)
            vkCmdEndRendering(command);
        open_pass.reset();
    };
    for (const R5RenderGraphFrameStep& step : execution.steps)
    {
        if (step.kind == R5RenderGraphFrameStepKind::Compute ||
            step.index >= execution.nodes.size() || execution.nodes[step.index].pass != open_pass)
            end_pass();
        const auto node_cpu_begin = std::chrono::steady_clock::now();
        std::string_view node_name;
        std::uint32_t query_index = std::numeric_limits<std::uint32_t>::max();
        if (step.kind == R5RenderGraphFrameStepKind::Compute)
        {
            if (step.index >= execution.compute_nodes.size())
                return false;
            node_name = execution.compute_nodes[step.index].node_id;
        }
        else
        {
            if (step.index >= execution.nodes.size())
                return false;
            node_name = execution.nodes[step.index].node_id;
        }
        if (measure_passes_ && measures_gpu && profile.query_count + 2 <= FrameProfileQueryCount)
        {
            query_index = profile.query_count;
            vkCmdWriteTimestamp2(command, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
                profile.query_pool, profile.query_count++);
        }
        const auto finish_profile_node = [&]() {
            if (query_index != std::numeric_limits<std::uint32_t>::max())
            {
                vkCmdWriteTimestamp2(command,
                    VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
                    profile.query_pool, profile.query_count++);
            }
            const auto node_cpu_end = std::chrono::steady_clock::now();
            const double cpu_ms = std::chrono::duration<double, std::milli>(
                node_cpu_end - node_cpu_begin).count();
            profiler::add_zone(node_name, node_cpu_begin, node_cpu_end);
            profile.nodes.push_back(
                {std::string(node_name), cpu_ms, query_index});
            const std::size_t position = static_cast<std::size_t>(&step - execution.steps.data());
            if (!std::ranges::contains(capture_steps, position, &std::pair<VkImage, std::size_t>::second))
                return;
            // No later node of the pass draws, because all draw to the same images.
            end_pass();
            capture_images(position);
        };
        if (step.kind == R5RenderGraphFrameStepKind::Compute)
        {
            const R5RenderGraphFrameComputeNode& node =
                execution.compute_nodes[step.index];
            record_barriers(node.image_barriers, node.buffer_barriers, node.memory_reuse);
            const std::uint32_t element_count = node.element_count != 0U ? node.element_count :
                r5_stream_draws(gameplay_scene_.draws, R5OrderedStream::None).end;
            const bool draws = node.work == R5RenderGraphComputeWork::Elements &&
                node.element_count == 0U;
            std::array<std::uint32_t, 2> groups = {(element_count + 63U) / 64U, 1U};
            if (node.work == R5RenderGraphComputeWork::SkinBatches)
                groups[0] = static_cast<std::uint32_t>(skin_batches_.size());
            else if (node.work == R5RenderGraphComputeWork::FrameTiles)
            {
                for (std::size_t axis = 0; axis != 2; ++axis)
                {
                    groups[axis] = (static_cast<std::uint32_t>(
                        gameplay_scene_.frame.resolution_and_inverse[axis]) +
                        R5RenderGraphTilePixels - 1U) / R5RenderGraphTilePixels;
                }
            }
            // What the game did not dispatch either while passes that are off took part.
            const bool map_stays =
                (node.node_id == "gameplay_rain_cull" && !gameplay_scene_.draws_drop_map) ||
                (node.node_id == "gameplay_wet_cull" && !gameplay_scene_.wet_cell);
            if (idle_passes_ && (groups[0] == 0U || groups[1] == 0U || map_stays ||
                    (node.node_id == "gameplay_smaa_weights" && !pass_runs(*generation, node.node_id))))
            {
                finish_profile_node();
                continue;
            }
            vkCmdBindPipeline(
                command, VK_PIPELINE_BIND_POINT_COMPUTE, node.pipeline);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE,
                node.pipeline_layout, 0,
                static_cast<std::uint32_t>(node.descriptor_sets.size()),
                node.descriptor_sets.data(), 0, nullptr);
            if (draws)
            {
                const std::array<std::uint32_t, 2> constants = {
                    element_count, node.view_index};
                vkCmdPushConstants(command, node.pipeline_layout,
                    VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants),
                    constants.data());
            }
            vkCmdDispatch(command, groups[0], groups[1], 1);
            finish_profile_node();
            continue;
        }
        const R5RenderGraphFrameGraphicsNode& node =
            execution.nodes[step.index];
        record_barriers(node.image_barriers, node.buffer_barriers, node.memory_reuse);
        if (idle_passes_ && !pass_runs(*generation, node.node_id))
        {
            finish_profile_node();
            continue;
        }
        std::vector<VkRenderingAttachmentInfo> colors;
        colors.reserve(node.color_attachments.size());
        for (const R5RenderGraphFrameColorAttachment& attachment :
            node.color_attachments)
        {
            VkRenderingAttachmentInfo color = {
                .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                .imageView = attachment.image_view,
                .imageLayout = attachment.layout,
                .loadOp = attachment.load_operation,
                .storeOp = attachment.store_operation,
            };
            if (node.operation == R5RenderGraphGraphicsOperation::DrawUi &&
                attachment.load_operation == VK_ATTACHMENT_LOAD_OP_CLEAR)
            {
                color.clearValue.color = node.node_id != "main_ui" ?
                    VkClearColorValue{{0.f, 0.f, 0.f, 0.f}} :
                    VkClearColorValue{{0.035f, 0.075f, 0.12f, 1.0f}};
            }
            colors.push_back(color);
        }
        VkRenderingAttachmentInfo depth = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        if (node.depth_attachment)
        {
            depth.imageView = node.depth_attachment->image_view;
            depth.imageLayout = node.depth_attachment->layout;
            depth.loadOp = node.depth_attachment->load_operation;
            depth.storeOp = node.depth_attachment->store_operation;
            depth.clearValue.depthStencil = {1.f, 0};
        }
        VkRect2D area = node.render_area;
        const auto keep_to = [&area](const std::array<float, 4>& pixels) {
            area.offset = {static_cast<std::int32_t>(pixels[0]), static_cast<std::int32_t>(pixels[1])};
            area.extent = {static_cast<std::uint32_t>(pixels[2] - pixels[0]),
                static_cast<std::uint32_t>(pixels[3] - pixels[1])};
        };
        if (node.node_id == "gameplay_water_scene")
            keep_to(gameplay_scene_.water_source);
        else if (node.node_id == "gameplay_distortion_scene")
            keep_to(r5_distortion_source(gameplay_scene_.frame));
        else if (node.node_id == "gameplay_distortion_mask" || node.node_id == "gameplay_distortion")
            keep_to(gameplay_scene_.frame.distortion_area);
        VkRect2D view = node.render_area;
        // The other cells of the wet map stay.
        if (node.node_id == "gameplay_wet_occlusion")
        {
            area.extent.width /= R5WetMap::Cells;
            area.extent.height /= R5WetMap::Cells;
            area.offset.x = R5WetMap::place(gameplay_scene_.wet_cell->x) *
                static_cast<std::int32_t>(area.extent.width);
            area.offset.y = R5WetMap::place(gameplay_scene_.wet_cell->z) *
                static_cast<std::int32_t>(area.extent.height);
            view = area;
        }
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = area,
            .layerCount = 1,
            .colorAttachmentCount =
                static_cast<std::uint32_t>(colors.size()),
            .pColorAttachments = colors.data(),
            .pDepthAttachment = node.depth_attachment ? &depth : nullptr,
        };
        if (open_pass != node.pass)
            vkCmdBeginRendering(command, &rendering);
        open_pass = node.pass;
        const VkViewport viewport = {
            .x = static_cast<float>(view.offset.x),
            .y = static_cast<float>(view.offset.y),
            .width = static_cast<float>(view.extent.width),
            .height = static_cast<float>(view.extent.height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        };
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &area);
        if (node.operation == R5RenderGraphGraphicsOperation::DrawUi)
        {
            if (!record_ui_packets(command, node.node_id == "gameplay_pda" ?
                        captured_ui_packets_[frame_index_] : ui_draw_packets_[frame_index_]))
                return false;
        }
        else
        {
            vkCmdBindPipeline(
                command, VK_PIPELINE_BIND_POINT_GRAPHICS, node.pipeline);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                node.pipeline_layout, 0,
                static_cast<std::uint32_t>(node.descriptor_sets.size()),
                node.descriptor_sets.data(), 0, nullptr);
            // Only the shaders that write the swapchain have some.
            const auto layout = std::ranges::find(generation->resolved_plan.nodes,
                node.node_id, &R5RenderGraphNodeLayout::node_id);
            if (layout != generation->resolved_plan.nodes.end() && !layout->push_constants.empty())
            {
                vkCmdPushConstants(command, node.pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT,
                    0, sizeof(output_correction_), &output_correction_);
            }
            // The interface binds indices of its own in between.
            if (canonical_geometry_arena_.index_buffer() != VK_NULL_HANDLE)
                vkCmdBindIndexBuffer(command, canonical_geometry_arena_.index_buffer(), 0,
                    VK_INDEX_TYPE_UINT16);
            const bool indexed = node.operation ==
                R5RenderGraphGraphicsOperation::DrawIndexedIndirect;
            if (indexed || node.operation ==
                    R5RenderGraphGraphicsOperation::DrawIndirect)
            {
                // A stream can hold a scene draw once for each shadow map, so
                // only its capacity limits the count that culling wrote.
                if (!gameplay_scene_.draws.empty() && has_commands(*generation, node.node_id))
                {
                    (indexed ? vkCmdDrawIndexedIndirectCount : vkCmdDrawIndirectCount)(command,
                        node.indirect_buffer, node.indirect_offset, node.indirect_count_buffer,
                        node.indirect_count_offset, node.indirect_max_draw_count,
                        indexed ? sizeof(VkDrawIndexedIndirectCommand) :
                            sizeof(VkDrawIndirectCommand));
                }
            }
            else if (node.operation ==
                R5RenderGraphGraphicsOperation::DrawInstanced)
            {
                // SV_InstanceID is the index of the blade.
                std::uint32_t first = 0;
                for (const R5SceneGrassBatch& batch : gameplay_scene_.grass_batches)
                {
                    if (batch.index_count != 0)
                    {
                        vkCmdDrawIndexed(command, batch.index_count, batch.blade_count,
                            meshes_[batch.geometry_index].canonical_addresses.first_index, 0,
                            first);
                    }
                    first += batch.blade_count;
                }
            }
            else if (node.operation ==
                R5RenderGraphGraphicsOperation::DrawOrdered)
            {
                // Same vertex and instance contract as a compacted command:
                // SV_InstanceID is the index of the draw record.
                const R5DrawRange range = r5_stream_draws(
                    gameplay_scene_.draws, node.ordered_stream);
                for (std::uint32_t index = range.first; index != range.end; ++index)
                {
                    const R5SceneDraw& draw = gameplay_scene_.draws[index];
                    vkCmdDrawIndexed(command, draw.index_count, 1, draw.first_index,
                        std::bit_cast<std::int32_t>(draw.vertex_offset), index);
                }
            }
            else if (r5_stream_has_work(gameplay_scene_, node.ordered_stream, node.operation))
            {
                vkCmdDraw(command, node.vertex_count, 1, 0, 0);
            }
        }
        finish_profile_node();
    }
    end_pass();
    if (!measure_passes_ && measures_gpu)
        vkCmdWriteTimestamp2(command, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
            profile.query_pool, profile.query_count++);
    record_barriers(execution.final_image_barriers, {});
    if (!render_graph_execution_reported_)
    {
        emit(DiagnosticSeverity::Info, "XRAY_R5_RENDER_GRAPH", VK_SUCCESS,
            "Executing render graph generation %llu with %u graphics nodes",
            static_cast<unsigned long long>(generation->generation),
            static_cast<unsigned>(execution.nodes.size()));
        render_graph_execution_reported_ = true;
    }
    return true;
}

bool VulkanCore::record_aborted_frame(VkCommandBuffer command)
{
    const auto& views = frame_resources_.views(R5FrameResource::FinalSdr);
    if (image_index_ >= images_.size() || image_index_ >= views.size())
        return false;
    FrameProfileSample& profile = frame_profiles_[frame_index_];
    profile.nodes.clear();
    profile.query_count = 0;

    VkImageMemoryBarrier2 barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .srcAccessMask = VK_ACCESS_2_NONE,
        .dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        .dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = images_[image_index_],
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    const VkDependencyInfo dependency = {
        .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier,
    };
    vkCmdPipelineBarrier2(command, &dependency);
    const VkRenderingAttachmentInfo color = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = views[image_index_],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .clearValue = {.color = {{0.f, 0.f, 0.f, 1.f}}},
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {{0, 0}, swapchain_extent_},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color,
    };
    vkCmdBeginRendering(command, &rendering);
    vkCmdEndRendering(command);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_NONE;
    barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier2(command, &dependency);
    return true;
}

Status VulkanCore::end_frame_impl()
{
    XRAY_PROFILER_ZONE("R5 end frame");
    plot_memory();
    if (!initialized_)
        return fail("end_frame", VK_ERROR_INITIALIZATION_FAILED, "Vulkan core is not initialized");
    if (fatal_)
        return Status::Fatal;
    if (validation_failed_.load(std::memory_order_relaxed))
        return fail("end_frame", VK_ERROR_VALIDATION_FAILED_EXT, "Vulkan validation reported an error");
    if (!frame_acquired_)
        return Status::Skipped;
    FrameSync& frame = frames_[frame_index_];
    const VkCommandBuffer command = command_buffers_[image_index_];
    if (!frame_aborted_ &&
        (!render_graph_layouts_ || !render_graph_layouts_->active()))
        return fail("record_render_graph", VK_ERROR_INITIALIZATION_FAILED,
            "Graph-only frame has no active R5 render graph");
    if (!frame_aborted_ && !graph_only_execution_reported_)
    {
        emit(DiagnosticSeverity::Info, "XRAY_R5_GRAPH_ONLY", VK_SUCCESS,
            "Legacy render-pass command recording is disabled; the active render graph owns the frame");
        graph_only_execution_reported_ = true;
    }
    // Without a world this frame, the frame slot still holds an earlier scene
    // whose meshes and materials may be gone, or nothing at all.
    const bool graph_reads_scene = !frame_aborted_ &&
        std::ranges::any_of(render_graph_layouts_->active()->resource_plan.buffers,
            [](const auto& buffer) {
                return buffer.lifetime == R5RenderGraphBufferLifetime::External;
            });
    if (graph_reads_scene && !gameplay_published_)
    {
        frame_aborted_ = !upload_empty_gameplay_scene();
    }
    auto profile_begin = std::chrono::steady_clock::now();
    if (!(frame_aborted_ ? record_aborted_frame(command) :
            record_render_graph(command)))
        return fail("record_render_graph", VK_ERROR_INITIALIZATION_FAILED,
            "Failed to record the active R5 render graph");
    set_frame_profile_cpu(FrameProfileStage::GraphRecord,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());

    VkBuffer screenshot_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation screenshot_memory = VK_NULL_HANDLE;
    VkMemoryPropertyFlags screenshot_memory_properties = 0;
    VkDeviceSize screenshot_allocation_size = 0;
    std::size_t screenshot_byte_size = 0;
    ScreenshotPixelFormat screenshot_pixel_format = ScreenshotPixelFormat::Rgba8;
    bool screenshot_copy_recorded = false;
    const auto destroy_screenshot_staging = [&]() noexcept
    {
        if (screenshot_buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, screenshot_buffer, nullptr);
        if (screenshot_memory != VK_NULL_HANDLE)
            memory_allocator_.free(screenshot_memory);
        screenshot_buffer = VK_NULL_HANDLE;
        screenshot_memory = VK_NULL_HANDLE;
    };

    if (screenshot_requested_)
    {
        bool supported_format = true;
        switch (swapchain_format_)
        {
        case VK_FORMAT_R8G8B8A8_UNORM:
        case VK_FORMAT_R8G8B8A8_SRGB:
            screenshot_pixel_format = ScreenshotPixelFormat::Rgba8;
            break;
        case VK_FORMAT_B8G8R8A8_UNORM:
        case VK_FORMAT_B8G8R8A8_SRGB:
            screenshot_pixel_format = ScreenshotPixelFormat::Bgra8;
            break;
        default:
            supported_format = false;
            break;
        }

        constexpr std::size_t ImageCodecMaxPixelCount = 64u * 1024u * 1024u;
        const std::size_t width = swapchain_extent_.width;
        const std::size_t height = swapchain_extent_.height;
        if (!swapchain_transfer_source_)
            fail_screenshot("swapchain images do not support transfer-source readback");
        else if (!supported_format)
            fail_screenshot("swapchain pixel format is unsupported for PNG screenshots");
        else if (width == 0 || height == 0 || width > std::numeric_limits<std::size_t>::max() / height ||
            width * height > ImageCodecMaxPixelCount ||
            width * height > std::numeric_limits<std::size_t>::max() / 4)
        {
            fail_screenshot("swapchain dimensions are invalid for PNG screenshots");
        }
        else
        {
            screenshot_byte_size = width * height * 4;
            VkBufferCreateInfo buffer_info = {
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .size = static_cast<VkDeviceSize>(screenshot_byte_size),
                .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            };
            VkResult screenshot_result =
                vkCreateBuffer(device_, &buffer_info, nullptr, &screenshot_buffer);
            if (screenshot_result != VK_SUCCESS)
            {
                fail_screenshot("staging buffer creation failed", screenshot_result);
            }
            else
            {
                screenshot_result = memory_allocator_.allocate_for_buffer(
                    screenshot_buffer, R5VulkanMemoryUsage::Readback,
                    "screenshot readback", screenshot_memory);
                if (screenshot_result != VK_SUCCESS)
                {
                    fail_screenshot("staging memory allocation failed", screenshot_result);
                    destroy_screenshot_staging();
                }
                else
                {
                    screenshot_allocation_size = screenshot_memory.size;
                    screenshot_memory_properties = screenshot_memory.properties;
                }
            }
        }

        if (screenshot_requested_ && screenshot_buffer != VK_NULL_HANDLE &&
            screenshot_memory != VK_NULL_HANDLE)
        {
          VkImageMemoryBarrier to_transfer = {
              .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
              .srcAccessMask = VK_ACCESS_MEMORY_READ_BIT,
              .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
              .oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
              .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
              .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
              .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
              .image = images_[image_index_],
              .subresourceRange = {
                  .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                   .baseMipLevel = 0,
                                   .levelCount = 1,
                                   .baseArrayLayer = 0,
                                   .layerCount = 1},
          };
          vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0,
                               nullptr, 1, &to_transfer);

          const VkBufferImageCopy copy = {
              .imageSubresource = {
                  .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                                   .mipLevel = 0,
                                   .baseArrayLayer = 0,
                                   .layerCount = 1},
              .imageExtent = {
                  .width = swapchain_extent_.width,
                              .height = swapchain_extent_.height,
                              .depth = 1},
          };
          vkCmdCopyImageToBuffer(command, images_[image_index_],
                                 VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                 screenshot_buffer, 1, &copy);

          VkImageMemoryBarrier to_present = to_transfer;
          to_present.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
          to_present.dstAccessMask = 0;
          to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
          to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
          vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                               VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                               nullptr, 0, nullptr, 1, &to_present);
          screenshot_copy_recorded = true;
        }
    }

    const bool capture = capture_requested_ && !frame_aborted_;
    if (capture && swapchain_transfer_source_)
    {
        capture_readback_.record(command, memory_allocator_, images_[image_index_],
            VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            {.source = "final", .node = "present", .format = swapchain_format_, .extent = swapchain_extent_});
    }
    if (const auto* const layout = active_render_graph_layout(); capture && layout)
    {
        for (const auto& [source, node, size] : {
                 std::tuple{R5CapturedShadowViews, "gameplay_shadow_views_find", 8U * R5ShadowViewStates},
                 std::tuple{R5CapturedSunViews, "gameplay_sun_views",
                     static_cast<std::uint32_t>(sizeof(R5GpuSunViews))}})
        {
            const auto views = std::ranges::find(layout->buffers, std::string_view(source),
                &R5RenderGraphVulkanBufferResource::source);
            if (views == layout->buffers.end())
                continue;
            capture_readback_.record(command, memory_allocator_, views->for_frame(frame_index_),
                {.source = views->source, .node = node,
                    .format = VK_FORMAT_R32G32_UINT, .extent = {size / 8, 1}});
        }
    }
    // If the engine has found the sun itself, it does not ask.
    if (const auto* const layout = active_render_graph_layout();
        layout && !frame_aborted_ && gameplay_scene_.frame.sun_direction[3] <= 0.f)
    {
        const auto views = std::ranges::find(layout->buffers, std::string_view(R5CapturedSunViews),
            &R5RenderGraphVulkanBufferResource::source);
        if (views != layout->buffers.end())
        {
            sun_views_[frame_index_].record(command, memory_allocator_, views->for_frame(frame_index_),
                {.source = views->source, .node = "gameplay_sun_views", .format = VK_FORMAT_R32G32_UINT,
                    .extent = {sizeof(R5GpuSunViewState) / 8, 1}});
        }
    }
    if (std::exchange(save_picture_update_, false) && !frame_aborted_ && swapchain_transfer_source_)
    {
        save_picture_.record_copy(physical_device_, memory_allocator_, command, images_[image_index_],
            swapchain_format_, swapchain_extent_);
        save_picture_correction_ = output_correction_;
    }
    if (std::exchange(save_picture_read_, false) &&
        save_picture_.record_read(command, frame_index_))
    {
        read_picture_correction_ = save_picture_correction_;
    }

    profile_begin = std::chrono::steady_clock::now();
    if (!check(vkEndCommandBuffer(command), "vkEndCommandBuffer"))
    {
        destroy_screenshot_staging();
        return Status::Fatal;
    }
    set_frame_profile_cpu(FrameProfileStage::CommandBufferEnd,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    if (validation_failed_.load(std::memory_order_relaxed))
    {
        destroy_screenshot_staging();
        return fail("end_frame", VK_ERROR_VALIDATION_FAILED_EXT, "Vulkan validation reported an error");
    }

    const VkSemaphore present_ready = render_finished_[image_index_];
    const VkSemaphoreSubmitInfo acquire_wait = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = frame.image_available,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .deviceIndex = 0,
    };
    const VkCommandBufferSubmitInfo command_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = command,
        .deviceMask = 0,
    };
    const VkSemaphoreSubmitInfo present_signal = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = present_ready,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .deviceIndex = 0,
    };
    std::unique_lock streaming_submission_lock(sampled_image_streaming_mutex_);
    const std::uint64_t frame_timeline_value = next_graphics_timeline_value_++;
    const VkSemaphoreSubmitInfo timeline_signal = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
        .semaphore = graphics_timeline_,
        .value = frame_timeline_value,
        .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
        .deviceIndex = 0,
    };
    const std::array<VkSemaphoreSubmitInfo, 2> signals = {
        present_signal, timeline_signal};
    const VkSubmitInfo2 submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &acquire_wait,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &command_info,
        .signalSemaphoreInfoCount = static_cast<std::uint32_t>(signals.size()),
        .pSignalSemaphoreInfos = signals.data(),
    };

    // Reset only after acquisition, image-fence waiting, and command recording have all succeeded.
    if (!check(vkResetFences(device_, 1, &frame.in_flight), "vkResetFences"))
    {
        destroy_screenshot_staging();
        return Status::Fatal;
    }
    profile_begin = std::chrono::steady_clock::now();
    VkResult submit_result = VK_SUCCESS;
    {
        std::lock_guard queue_lock(graphics_queue_mutex_);
        submit_result = vkQueueSubmit2(graphics_queue_, 1, &submit, frame.in_flight);
    }
    if (submit_result != VK_SUCCESS)
    {
        destroy_screenshot_staging();
        frame_acquired_ = false;
        char message[96] = {};
        std::snprintf(message, sizeof(message), "Unexpected submit result (%d)", static_cast<int>(submit_result));
        return fail("vkQueueSubmit2", submit_result, message);
    }
    set_frame_profile_cpu(FrameProfileStage::QueueSubmit,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    last_graphics_timeline_value_ = frame_timeline_value;
    streaming_submission_lock.unlock();
    if (graph_reads_scene && gameplay_published_)
        ++gameplay_frames_drawn_;
    FrameProfileSample& submitted_sample = frame_profiles_[frame_index_];
    submitted_sample.input_time = std::exchange(input_time_, std::nullopt);
    if (submitted_sample.input_time)
    {
        double waited = 0;
        for (const FrameProfileStage stage : {FrameProfileStage::FrameFenceWait,
                 FrameProfileStage::AcquireImage, FrameProfileStage::PresentFenceWait,
                 FrameProfileStage::ImageFenceWait})
            waited += submitted_sample.cpu_ms[static_cast<std::size_t>(stage)];
        const auto now = profiler::Clock::now();
        input_pacer_.frame_submitted(now,
            now - *submitted_sample.input_time - R5InputPacer::Milliseconds(waited));
    }
    submitted_sample.submitted = true;
    submitted_sample.history_number = profiler::frame_history().current_number();
    image_in_flight_[image_index_] = frame.in_flight;
    if (render_graph_layouts_ && render_graph_layouts_->active())
    {
        std::string diagnostics;
        if (!render_graph_layouts_->notify_frame_submitted(
                frame_index_, diagnostics))
        {
            destroy_screenshot_staging();
            frame_acquired_ = false;
            return fail("render graph frame submission",
                VK_ERROR_INITIALIZATION_FAILED, diagnostics.c_str());
        }
    }

    if (capture)
    {
        capture_requested_ = false;
        if (!check(vkWaitForFences(device_, 1, &frame.in_flight, VK_TRUE,
                std::numeric_limits<std::uint64_t>::max()), "vkWaitForFences(capture)"))
        {
            destroy_screenshot_staging();
            return Status::Fatal;
        }
        captured_images_ = capture_readback_.take(memory_allocator_);
        capture_ready_ = true;
    }

    if (screenshot_copy_recorded)
    {
        const VkResult wait_result = vkWaitForFences(device_, 1, &frame.in_flight, VK_TRUE,
            std::numeric_limits<std::uint64_t>::max());
        if (wait_result != VK_SUCCESS)
        {
            fail_screenshot("GPU wait failed during screenshot readback", wait_result);
            return fail("vkWaitForFences(screenshot)", wait_result,
                "GPU wait failed during synchronous screenshot readback");
        }

        void* mapped = nullptr;
        VkResult screenshot_result = memory_allocator_.map(screenshot_memory, &mapped);
        if (screenshot_result != VK_SUCCESS || !mapped)
        {
            fail_screenshot("staging memory mapping failed", screenshot_result);
        }
        else
        {
            if (!(screenshot_memory_properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
            {
              screenshot_result =
                  memory_allocator_.invalidate(screenshot_memory);
            }

            if (screenshot_result != VK_SUCCESS)
            {
                fail_screenshot("staging memory invalidation failed", screenshot_result);
            }
            else
            {
                try
                {
                    screenshot_image_.pixels.resize(screenshot_byte_size);
                    std::memcpy(screenshot_image_.pixels.data(), mapped, screenshot_byte_size);
                    screenshot_image_.extent = { swapchain_extent_.width, swapchain_extent_.height };
                    screenshot_image_.format = screenshot_pixel_format;
                    screenshot_image_.correction = output_correction_;
                    screenshot_requested_ = false;
                    screenshot_result_ = ScreenshotReadbackResult::Captured;
                    emit(DiagnosticSeverity::Info, "screenshot", VK_SUCCESS,
                        "Captured %ux%u swapchain image", swapchain_extent_.width,
                        swapchain_extent_.height);
                }
                catch (...)
                {
                    fail_screenshot("host allocation failed while copying screenshot pixels",
                        VK_ERROR_OUT_OF_HOST_MEMORY);
                }
            }
            memory_allocator_.unmap(screenshot_memory);
        }
        destroy_screenshot_staging();
    }

    const VkFence present_fence = present_fences_[image_index_];
    VkSwapchainPresentFenceInfoKHR present_fence_info = {
        .sType = swapchain_maintenance1_flavor_ ==
                         detail::SwapchainMaintenance1Flavor::Khr
                     ? VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_KHR
                     : VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT};
    present_fence_info.swapchainCount = 1;
    present_fence_info.pFences = &present_fence;
    VkPresentInfoKHR present = {
        .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .pNext = &present_fence_info,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &present_ready,
        .swapchainCount = 1,
        .pSwapchains = &swapchain_,
        .pImageIndices = &image_index_,
    };
    profile_begin = std::chrono::steady_clock::now();
    VkResult present_result = VK_SUCCESS;
    {
        std::lock_guard queue_lock(graphics_queue_mutex_);
        present_result = vkQueuePresentKHR(present_queue_, &present);
    }
    set_frame_profile_cpu(FrameProfileStage::QueuePresent,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    present_fence_pending_[image_index_] = detail::present_result_enqueued(present_result);
    const detail::ResultClass present_class = detail::classify_present_result(present_result);

    frame_acquired_ = false;
    const bool recreate = recreate_after_present_ || present_class == detail::ResultClass::Recoverable;
    recreate_after_present_ = false;
    frame_index_ = (frame_index_ + 1) % FramesInFlight;

    if (present_class == detail::ResultClass::Fatal)
    {
        char message[96] = {};
        std::snprintf(message, sizeof(message), "Unexpected present result (%d)", static_cast<int>(present_result));
        return fail("vkQueuePresentKHR", present_result, message);
    }
    if (validation_failed_.load(std::memory_order_relaxed))
        return fail("end_frame", VK_ERROR_VALIDATION_FAILED_EXT, "Vulkan validation reported an error");
    if (recreate)
        return recreate_swapchain_impl(frame_window_state_, present_result == VK_ERROR_SURFACE_LOST_KHR);
    return Status::Success;
}

Status VulkanCore::end_frame() noexcept
{
    try
    {
        return end_frame_impl();
    }
    catch (const std::bad_alloc&)
    {
        return fail("end_frame", VK_ERROR_OUT_OF_HOST_MEMORY, "Host memory allocation failed");
    }
    catch (...)
    {
        return fail("end_frame", VK_ERROR_UNKNOWN, "Unexpected exception while ending a frame");
    }
}

void VulkanCore::wait_before_input(bool wait) noexcept
{
    // Whether the GPU has finished the frame before the time that the pacer tells.
    const auto finishes = [this](std::uint32_t frame_index, bool older_finished) {
        const auto until = input_pacer_.input_time(older_finished);
        if (!until)
            return false;
        const std::chrono::nanoseconds left = *until - profiler::Clock::now();
        return vkWaitForFences(device_, 1, &frames_[frame_index].in_flight, VK_TRUE,
            static_cast<std::uint64_t>(std::max<std::int64_t>(left.count(), 0))) == VK_SUCCESS;
    };
    // begin_frame reports the errors of the fences.
    if (wait && initialized_ && !fatal_ && finishes(frame_index_, false))
    {
        collect_frame_profile(frame_index_);
        finishes((frame_index_ + 1) % FramesInFlight, true);
    }
    input_time_ = profiler::Clock::now();
}

Status VulkanCore::abort_frame() noexcept
{
    if (fatal_)
        return Status::Fatal;
    if (!frame_acquired_)
        return Status::Skipped;
    frame_aborted_ = true;
    return Status::Success;
}

bool VulkanCore::request_screenshot() noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        swapchain_ == VK_NULL_HANDLE)
    {
        emit(DiagnosticSeverity::Warning, "screenshot", VK_ERROR_INITIALIZATION_FAILED,
            "Screenshot request rejected because the Vulkan swapchain is unavailable");
        return false;
    }
    if (!swapchain_transfer_source_)
    {
        emit(DiagnosticSeverity::Warning, "screenshot", VK_ERROR_FEATURE_NOT_PRESENT,
            "Screenshot request rejected because swapchain transfer-source usage is unsupported");
        return false;
    }
    if (screenshot_requested_ || screenshot_result_ != ScreenshotReadbackResult::None)
    {
        emit(DiagnosticSeverity::Warning, "screenshot", VK_NOT_READY,
            "Screenshot request rejected because another request is pending");
        return false;
    }

    screenshot_requested_ = true;
    screenshot_image_ = {};
    emit(DiagnosticSeverity::Info, "screenshot", VK_SUCCESS,
        "Queued synchronous swapchain screenshot");
    return true;
}

bool VulkanCore::take_save_picture(ScreenshotImage& picture, bool wait) noexcept
{
    if (wait && save_picture_.reading() && device_ != VK_NULL_HANDLE &&
        vkWaitForFences(device_, 1, &frames_[save_picture_.frame()].in_flight, VK_TRUE,
            std::numeric_limits<std::uint64_t>::max()) == VK_SUCCESS)
    {
        save_picture_.frame_finished(save_picture_.frame());
    }
    if (!save_picture_.take(memory_allocator_, picture))
        return false;
    picture.correction = read_picture_correction_;
    return true;
}

ScreenshotReadbackResult VulkanCore::take_screenshot_result(ScreenshotImage& image) noexcept
{
    const ScreenshotReadbackResult result = screenshot_result_;
    if (result == ScreenshotReadbackResult::Captured)
        image = std::move(screenshot_image_);
    else if (result == ScreenshotReadbackResult::Failed)
        image = {};

    if (result != ScreenshotReadbackResult::None)
    {
        screenshot_result_ = ScreenshotReadbackResult::None;
        screenshot_image_ = {};
    }
    return result;
}

bool VulkanCore::stage_render_graph_layout(
    const R5RenderGraphLayoutPlan& plan, std::string& diagnostics) noexcept
{
    return stage_render_graph_layout(plan, {}, {}, {}, diagnostics);
}

bool VulkanCore::stage_render_graph_layout(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    std::string& diagnostics) noexcept
{
    return stage_render_graph_layout(layout, resources, {}, {}, diagnostics);
}

bool VulkanCore::stage_render_graph_layout(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    std::string& diagnostics) noexcept
{
    return stage_render_graph_layout(
        layout, resources, synchronization, {}, diagnostics);
}

bool VulkanCore::stage_render_graph_layout(
    const R5RenderGraphLayoutPlan& layout,
    const R5RenderGraphResourcePlan& resources,
    const R5RenderGraphSynchronizationPlan& synchronization,
    const R5RenderGraphRenderingPlan& rendering,
    std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!initialized_ || !render_graph_layouts_ || frame_acquired_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed))
    {
        diagnostics =
            "Render-graph layout staging requires an initialized Vulkan core between frames";
        return false;
    }
    try
    {
        R5RenderGraphResourcePlan sized_resources = resources;
        R5RenderGraphRenderingPlan sized_rendering = rendering;
        for (std::size_t index = 0; index != sun_shadow_sizes_.size(); ++index)
        {
            if (sun_shadow_sizes_[index] != 0U)
                resize_r5_render_graph_depth_image(
                    "gameplay_sun_shadow_opaque" + std::to_string(index) + ".depth",
                    {sun_shadow_sizes_[index], sun_shadow_sizes_[index]}, sized_resources,
                    sized_rendering);
        }
        const auto scaled = [this](std::uint32_t size) {
            return std::max((size * render_scale_ + 50U) / 100U, 1U);
        };
        scale_r5_render_graph_scene(render_scale_ == 100U ? R5RenderGraphExtent2D{} :
                R5RenderGraphExtent2D{scaled(swapchain_extent_.width), scaled(swapchain_extent_.height)},
            sized_resources, sized_rendering);
        if (!render_graph_layouts_->stage(layout, sized_resources, synchronization,
                sized_rendering, swapchain_extent_, swapchain_format_, diagnostics))
        {
            return false;
        }
        const R5RenderGraphVulkanLayoutGeneration* pending =
            render_graph_layouts_->pending();
        std::vector<R5RenderGraphVulkanDescriptorWrite> writes;
        if (pending)
        {
            for (const R5RenderGraphDescriptorBindingLayout& binding :
                pending->resolved_plan.shared_sets[1].bindings)
            {
                if (binding.semantic_source ==
                    "builtin.scene.materialTextures")
                {
                    R5RenderGraphVulkanDescriptorWrite write;
                    write.descriptor_set = 1;
                    write.binding = binding.binding;
                    write.kind = R5SpirvDescriptorKind::SampledImage;
                    write.image.imageView = neutral_light_view_;
                    write.image.imageLayout =
                        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    writes.push_back(write);
                }
                else if (binding.semantic_source ==
                    "builtin.scene.materialSamplers")
                {
                    for (std::uint32_t index = 0;
                         index != binding.descriptor_count; ++index)
                    {
                        R5RenderGraphVulkanDescriptorWrite write;
                        write.descriptor_set = 1;
                        write.binding = binding.binding;
                        write.array_element = index;
                        write.kind = R5SpirvDescriptorKind::Sampler;
                        write.image.sampler =
                            index == R5GameplaySamplerClamp ? clamp_sampler_ :
                            index == R5GameplaySamplerPointClamp ? point_clamp_sampler_ :
                            index == R5GameplaySamplerLinear ? linear_sampler_ :
                            index == R5GameplaySamplerShadow ? shadow_sampler_ : wrap_sampler_;
                        writes.push_back(write);
                    }
                }
            }
            for (std::uint32_t frame_index = 0;
                 frame_index != FramesInFlight; ++frame_index)
            {
                auto frame_writes =
                    build_r5_render_graph_external_buffer_descriptor_writes(
                        *pending, frame_index,
                        gameplay_uploads_[frame_index].resources);
                writes.insert(writes.end(),
                    std::make_move_iterator(frame_writes.begin()),
                    std::make_move_iterator(frame_writes.end()));
            }
        }
        return writes.empty() ||
            render_graph_layouts_->write_pending(writes, diagnostics);
    }
    catch (const std::bad_alloc&)
    {
        diagnostics =
            "Host memory allocation failed while staging a render-graph layout";
    }
    catch (...)
    {
        diagnostics = "Unexpected exception while staging a render-graph layout";
    }
    return false;
}

bool VulkanCore::publish_render_graph_layout_at_frame_boundary(
    std::string& diagnostics, bool keep_active) noexcept
{
    diagnostics.clear();
    if (!initialized_ || !render_graph_layouts_ || frame_acquired_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed))
    {
        diagnostics =
            "Render-graph layout publication requires an initialized Vulkan core between frames";
        return false;
    }
    try
    {
        if (render_graph_layouts_->publish_at_frame_boundary(keep_active))
        {
            // A crash later in the session must not lose the compiled pipelines.
            start_pipeline_cache_save();
            return true;
        }
        diagnostics = "No staged render-graph layout can be published";
    }
    catch (const std::bad_alloc&)
    {
        diagnostics =
            "Host memory allocation failed while publishing a render-graph layout";
    }
    catch (...)
    {
        diagnostics = "Unexpected exception while publishing a render-graph layout";
    }
    return false;
}

bool VulkanCore::switch_to_kept_render_graph() noexcept
{
    return initialized_ && render_graph_layouts_ && !frame_acquired_ && !fatal_ &&
        !validation_failed_.load(std::memory_order_relaxed) &&
        render_graph_layouts_->switch_to_kept(swapchain_extent_, swapchain_format_);
}

void VulkanCore::forget_kept_render_graph() noexcept
{
    if (render_graph_layouts_)
        render_graph_layouts_->forget_kept();
}

void VulkanCore::clear_persistent_resources() noexcept
{
    if (render_graph_layouts_ &&
        check(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(persistent resources)"))
        render_graph_layouts_->clear_persistent();
}

bool VulkanCore::stage_render_graph_pipeline_reload(
    const R5RenderGraphRenderingPlan& rendering,
    std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!initialized_ || !render_graph_layouts_ || frame_acquired_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed))
    {
        diagnostics =
            "Render-graph shader staging requires an initialized Vulkan core between frames";
        return false;
    }
    try
    {
        return render_graph_layouts_->stage_pipeline_reload(
            rendering, diagnostics);
    }
    catch (const std::bad_alloc&)
    {
        diagnostics =
            "Host memory allocation failed while staging render-graph shaders";
    }
    catch (...)
    {
        diagnostics = "Unexpected exception while staging render-graph shaders";
    }
    return false;
}

bool VulkanCore::publish_render_graph_pipeline_reload_at_frame_boundary(
    std::string& diagnostics) noexcept
{
    diagnostics.clear();
    if (!initialized_ || !render_graph_layouts_ || frame_acquired_ || fatal_ ||
        validation_failed_.load(std::memory_order_relaxed))
    {
        diagnostics =
            "Render-graph shader publication requires an initialized Vulkan core between frames";
        return false;
    }
    try
    {
        if (render_graph_layouts_->publish_pipeline_reload_at_frame_boundary())
            return true;
        diagnostics = "No staged render-graph shader pipelines can be published";
    }
    catch (const std::bad_alloc&)
    {
        diagnostics =
            "Host memory allocation failed while publishing render-graph shaders";
    }
    catch (...)
    {
        diagnostics = "Unexpected exception while publishing render-graph shaders";
    }
    return false;
}

const R5RenderGraphVulkanLayoutGeneration*
VulkanCore::active_render_graph_layout() const noexcept
{
    return render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
}

const R5RenderGraphVulkanLayoutGeneration*
VulkanCore::pending_render_graph_layout() const noexcept
{
    return render_graph_layouts_ ? render_graph_layouts_->pending() : nullptr;
}

void VulkanCore::fail_screenshot(const char* reason, VkResult result) noexcept
{
    if (!screenshot_requested_)
        return;

    emit(DiagnosticSeverity::Warning, "screenshot", result,
        "%s", reason ? reason : "Screenshot readback failed");
    screenshot_requested_ = false;
    screenshot_result_ = ScreenshotReadbackResult::Failed;
    screenshot_image_ = {};
}

VkResult VulkanCore::wait_pending_present_fences(const std::vector<VkFence>& fences,
    std::vector<bool>& pending) noexcept
{
    const std::size_t count = std::min(fences.size(), pending.size());
    for (std::size_t index = 0; index < count; ++index)
    {
        if (!pending[index] || fences[index] == VK_NULL_HANDLE)
            continue;
        const VkResult result = vkWaitForFences(device_, 1, &fences[index], VK_TRUE,
            std::numeric_limits<std::uint64_t>::max());
        if (result == VK_SUCCESS || result == VK_ERROR_DEVICE_LOST)
            pending[index] = false;
        if (result != VK_SUCCESS)
            return result;
    }
    return VK_SUCCESS;
}

void VulkanCore::invalidate_world_pipelines() noexcept
{
    bootstrap_world_pipeline_.occupied = false;
    if (++bootstrap_world_pipeline_.generation == 0)
        bootstrap_world_pipeline_.generation = 1;
    bootstrap_sampled_opaque_pipeline_.occupied = false;
    if (++bootstrap_sampled_opaque_pipeline_.generation == 0)
        bootstrap_sampled_opaque_pipeline_.generation = 1;
}

void VulkanCore::destroy_ui_pipelines() noexcept
{
    for (UiPipelineResource& resource : ui_pipelines_)
    {
        if (device_ != VK_NULL_HANDLE && resource.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, resource.pipeline, nullptr);
        resource.pipeline = VK_NULL_HANDLE;
        resource.occupied = false;
        if (++resource.generation == 0)
            resource.generation = 1;
    }
}

void VulkanCore::destroy_swapchain() noexcept
{
    if (device_ != VK_NULL_HANDLE)
    {
        for (VkSemaphore semaphore : render_finished_)
        {
            if (semaphore != VK_NULL_HANDLE)
                vkDestroySemaphore(device_, semaphore, nullptr);
        }
        for (VkFence fence : present_fences_)
        {
            if (fence != VK_NULL_HANDLE)
                vkDestroyFence(device_, fence, nullptr);
        }
    }
    render_finished_.clear();
    present_fences_.clear();
    present_fence_pending_.clear();

    if (device_ != VK_NULL_HANDLE && command_pool_ != VK_NULL_HANDLE && !command_buffers_.empty())
    {
        vkFreeCommandBuffers(device_, command_pool_, static_cast<std::uint32_t>(command_buffers_.size()),
            command_buffers_.data());
    }
    command_buffers_.clear();

    if (device_ != VK_NULL_HANDLE)
    {
        destroy_ui_pipelines();
        if (bootstrap_sampled_opaque_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, bootstrap_sampled_opaque_pipeline_.pipeline, nullptr);
        if (bootstrap_world_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, bootstrap_world_pipeline_.pipeline, nullptr);
        if (render_pass_ != VK_NULL_HANDLE)
            vkDestroyRenderPass(device_, render_pass_, nullptr);
        frame_resources_.reset();
    }
    // Swapchain retirement removes only the Vulkan payload. The logical slot
    // and generation remain stable so already-published handles survive recreation.
    for (WorldPipelineResource* resource : {
             &bootstrap_sampled_opaque_pipeline_, &bootstrap_world_pipeline_})
    {
        resource->pipeline = VK_NULL_HANDLE;
        resource->render_pass = VK_NULL_HANDLE;
        resource->attributes = {};
        resource->vertex_stride = 0;
        resource->attribute_count = 0;
        resource->main_pass = {};
        resource->occupied = false;
    }
    render_pass_ = VK_NULL_HANDLE;
    images_.clear();
    image_in_flight_.clear();

    if (device_ != VK_NULL_HANDLE && swapchain_ != VK_NULL_HANDLE)
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    swapchain_format_ = VK_FORMAT_UNDEFINED;
    swapchain_extent_ = {};
    swapchain_transfer_source_ = false;
    observed_extent_ = {};
}

void VulkanCore::shutdown() noexcept
{
    stop_sampled_image_upload_worker();
    if (pipeline_cache_save_.valid())
        pipeline_cache_save_.wait();
    const bool was_initialized = initialized_;
    bool clean_shutdown = !fatal_ && !validation_failed_.load(std::memory_order_relaxed);
    invalidate_world_pipelines();
    if (device_ != VK_NULL_HANDLE)
    {
        const VkResult wait_result = vkDeviceWaitIdle(device_);
        if (wait_result != VK_SUCCESS)
        {
            clean_shutdown = false;
            fatal_ = true;
            shutdown_failed_ = true;
            emit(DiagnosticSeverity::Error, "vkDeviceWaitIdle(shutdown)", wait_result,
                "Vulkan operation failed during shutdown (%d)", static_cast<int>(wait_result));
            if (wait_result != VK_ERROR_DEVICE_LOST)
                return;
        }
    }

    if (device_ != VK_NULL_HANDLE)
    {
        const VkResult present_wait = wait_pending_present_fences(present_fences_, present_fence_pending_);
        if (present_wait != VK_SUCCESS)
        {
            clean_shutdown = false;
            fatal_ = true;
            shutdown_failed_ = true;
            emit(DiagnosticSeverity::Error, "vkWaitForFences(shutdown present)", present_wait,
                "Vulkan present-fence wait failed during shutdown (%d)", static_cast<int>(present_wait));
            if (present_wait != VK_ERROR_DEVICE_LOST)
                return;
        }
    }

    render_graph_layouts_.reset();
    destroy_swapchain();
    if (device_ != VK_NULL_HANDLE)
    {
        destroy_dynamic_upload();
        for (GameplayUploadFrame& upload : gameplay_uploads_)
        {
            if (upload.mapped)
                memory_allocator_.unmap(upload.memory);
            if (upload.buffer != VK_NULL_HANDLE)
                vkDestroyBuffer(device_, upload.buffer, nullptr);
            if (upload.memory != VK_NULL_HANDLE)
                memory_allocator_.free(upload.memory);
            upload = {};
        }
        for (SkinnedVertexBuffer& target : skinned_vertices_)
            destroy_skinned_vertices(target);
        gameplay_static_cache_ = {};
        gameplay_static_cache_reported_ = false;
        retired_mesh_generations_.resize(std::max(retired_mesh_generations_.size(), meshes_.size()), 1);
        for (std::size_t slot = 0; slot < meshes_.size(); ++slot)
        {
            std::uint32_t generation = meshes_[slot].generation + 1;
            if (generation == 0)
                generation = 1;
            retired_mesh_generations_[slot] = generation;
        }
        meshes_.clear();
        retired_geometry_.clear();
        for (SampledOpaqueMaterialResource& material : sampled_opaque_materials_)
        {
            if (material.occupied && valid_handle_value(material.texture) &&
                material.texture.owner == resource_owner_ && material.texture.slot < textures_.size())
            {
                TextureResource& texture = textures_[material.texture.slot];
                if (texture.occupied && texture.generation == material.texture.generation &&
                    texture.material_ref_count != 0)
                    --texture.material_ref_count;
            }
            if (material.occupied && valid_handle_value(material.lightmap) &&
                material.lightmap.owner == resource_owner_ && material.lightmap.slot < textures_.size())
            {
                TextureResource& lightmap = textures_[material.lightmap.slot];
                if (lightmap.occupied && lightmap.generation == material.lightmap.generation &&
                    lightmap.material_ref_count != 0)
                    --lightmap.material_ref_count;
            }
            if (material.occupied)
            {
                for (const TextureHandle handle : material.surface_textures.handles)
                {
                    if (!valid_handle_value(handle) ||
                        handle.owner != resource_owner_ ||
                        handle.slot >= textures_.size())
                        continue;
                    TextureResource& surface_texture = textures_[handle.slot];
                    if (surface_texture.occupied &&
                        surface_texture.generation == handle.generation &&
                        surface_texture.material_ref_count != 0)
                        --surface_texture.material_ref_count;
                }
            }
            material.texture = {};
            material.lightmap = {};
            material.surface_textures = {};
            material.descriptor_set = VK_NULL_HANDLE;
            material.retain_count = 0;
            material.occupied = false;
            if (++material.generation == 0)
                material.generation = 1;
        }
        sampled_opaque_materials_.clear();
        for (TextureResource& texture : textures_)
            destroy_texture_resource(texture);
        textures_.clear();
        destroy_sampled_image_streaming_resources();
        if (pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
        pipeline_layout_ = VK_NULL_HANDLE;
        if (ui_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(device_, ui_pipeline_layout_, nullptr);
        ui_pipeline_layout_ = VK_NULL_HANDLE;
        if (clamp_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, clamp_sampler_, nullptr);
        clamp_sampler_ = VK_NULL_HANDLE;
        if (point_clamp_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, point_clamp_sampler_, nullptr);
        point_clamp_sampler_ = VK_NULL_HANDLE;
        if (shadow_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, shadow_sampler_, nullptr);
        shadow_sampler_ = VK_NULL_HANDLE;
        for (const TextureSampler& entry : texture_samplers_)
            vkDestroySampler(device_, entry.sampler, nullptr);
        texture_samplers_.clear();
        wrap_sampler_ = linear_sampler_ = VK_NULL_HANDLE;
        if (material_lut_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, material_lut_view_, nullptr);
        material_lut_view_ = VK_NULL_HANDLE;
        if (material_lut_image_ != VK_NULL_HANDLE)
            vkDestroyImage(device_, material_lut_image_, nullptr);
        material_lut_image_ = VK_NULL_HANDLE;
        if (material_lut_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(material_lut_memory_);
        material_lut_memory_ = VK_NULL_HANDLE;
        if (placeholder_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, placeholder_view_, nullptr);
        placeholder_view_ = VK_NULL_HANDLE;
        if (neutral_black_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, neutral_black_view_, nullptr);
        neutral_black_view_ = VK_NULL_HANDLE;
        if (neutral_black_array_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, neutral_black_array_view_, nullptr);
        neutral_black_array_view_ = VK_NULL_HANDLE;
        if (neutral_light_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, neutral_light_view_, nullptr);
        neutral_light_view_ = VK_NULL_HANDLE;
        if (neutral_light_image_ != VK_NULL_HANDLE)
            vkDestroyImage(device_, neutral_light_image_, nullptr);
        neutral_light_image_ = VK_NULL_HANDLE;
        if (neutral_light_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(neutral_light_memory_);
        neutral_light_memory_ = VK_NULL_HANDLE;
        if (neutral_environment_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(
                device_, neutral_environment_view_, nullptr);
        neutral_environment_view_ = VK_NULL_HANDLE;
        if (neutral_environment_image_ != VK_NULL_HANDLE)
            vkDestroyImage(
                device_, neutral_environment_image_, nullptr);
        neutral_environment_image_ = VK_NULL_HANDLE;
        if (neutral_environment_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(neutral_environment_memory_);
        neutral_environment_memory_ = VK_NULL_HANDLE;
        if (ui_constants_mapped_)
            memory_allocator_.unmap(ui_constants_memory_);
        ui_constants_mapped_ = nullptr;
        if (ui_constants_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, ui_constants_buffer_, nullptr);
        ui_constants_buffer_ = VK_NULL_HANDLE;
        if (ui_constants_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(ui_constants_memory_);
        ui_constants_memory_ = VK_NULL_HANDLE;
        ui_constants_memory_properties_ = 0;
        if (descriptor_pool_ != VK_NULL_HANDLE)
            vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
        descriptor_pool_ = VK_NULL_HANDLE;
        if (sampled_image_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(device_, sampled_image_layout_, nullptr);
        sampled_image_layout_ = VK_NULL_HANDLE;
        if (ui_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(device_, ui_layout_, nullptr);
        ui_layout_ = VK_NULL_HANDLE;
        for (FrameSync& frame : frames_)
        {
            if (frame.in_flight != VK_NULL_HANDLE)
                vkDestroyFence(device_, frame.in_flight, nullptr);
            if (frame.image_available != VK_NULL_HANDLE)
                vkDestroySemaphore(device_, frame.image_available, nullptr);
            frame = {};
        }
        for (FrameProfileSample& profile : frame_profiles_)
        {
            if (profile.query_pool != VK_NULL_HANDLE)
                vkDestroyQueryPool(device_, profile.query_pool, nullptr);
            profile = {};
        }
        if (command_pool_ != VK_NULL_HANDLE)
            vkDestroyCommandPool(device_, command_pool_, nullptr);
        command_pool_ = VK_NULL_HANDLE;
        if (!fatal_)
            save_pipeline_cache();
        if (pipeline_cache_ != VK_NULL_HANDLE)
            vkDestroyPipelineCache(device_, pipeline_cache_, nullptr);
        pipeline_cache_ = VK_NULL_HANDLE;
        canonical_geometry_arena_.shutdown();
        save_picture_.destroy(memory_allocator_);
        capture_readback_.destroy(memory_allocator_);
        for (R5CaptureReadback& views : sun_views_)
            views.destroy(memory_allocator_);
        memory_allocator_.shutdown();
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }
    graphics_queue_ = VK_NULL_HANDLE;
    present_queue_ = VK_NULL_HANDLE;
    physical_device_ = VK_NULL_HANDLE;
    physical_device_properties_ = {};
    graphics_family_ = 0;
    present_family_ = 0;
    swapchain_maintenance1_flavor_ = detail::SwapchainMaintenance1Flavor::None;
    khr_surface_maintenance1_enabled_ = false;
    ext_surface_maintenance1_enabled_ = false;
    memory_budget_enabled_ = false;

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE)
        surface_provider_.destroy_surface(instance_, surface_);
    surface_ = VK_NULL_HANDLE;

    if (debug_messenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE)
    {
        const auto destroy_debug = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_debug)
            destroy_debug(instance_, debug_messenger_, nullptr);
        debug_messenger_ = VK_NULL_HANDLE;
    }
    if (instance_ != VK_NULL_HANDLE)
    {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }

    frame_index_ = 0;
    image_index_ = 0;
    frame_window_state_ = {};
    frame_acquired_ = false;
    recreate_after_present_ = false;
    validation_enabled_ = false;
    initialized_ = false;
    screenshot_requested_ = false;
    screenshot_result_ = ScreenshotReadbackResult::None;
    screenshot_image_ = {};

    if (was_initialized && clean_shutdown && !fatal_ &&
        !validation_failed_.load(std::memory_order_relaxed))
    {
        emit(DiagnosticSeverity::Info, "shutdown", VK_SUCCESS, "XRAY_R5_V1 core shut down cleanly");
    }
}

PixelExtent VulkanCore::extent() const noexcept
{
  return {
      .width = swapchain_extent_.width,
      .height = swapchain_extent_.height};
}

PixelExtent VulkanCore::scene_extent() const noexcept
{
    const R5RenderGraphVulkanLayoutGeneration* active =
        render_graph_layouts_ ? render_graph_layouts_->active() : nullptr;
    const R5RenderGraphExtent2D scene =
        active ? active->resource_plan.scene_extent : R5RenderGraphExtent2D{};
    return scene == R5RenderGraphExtent2D{} ? extent() : PixelExtent{scene.width, scene.height};
}

bool VulkanCore::validation_enabled() const noexcept
{
    return validation_enabled_;
}

bool VulkanCore::validation_failed() const noexcept
{
    return validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::fatal_failed() const noexcept
{
    return fatal_;
}

bool VulkanCore::shutdown_failed() const noexcept
{
    return shutdown_failed_;
}

const FrameStatisticsSnapshot& VulkanCore::frame_statistics() const noexcept
{
    return frame_statistics_;
}

R5CanonicalGeometryArenaRuntimeStatistics
VulkanCore::geometry_arena_statistics() const noexcept
{
    return canonical_geometry_arena_.statistics();
}
} // namespace xray::render::r5
