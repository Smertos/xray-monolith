#include "R5VulkanCore.h"
#include "R5PipelineCacheFile.h"
#include "R5RenderGraphExecution.h"
#include "R5RenderGraphVulkanLayout.h"
#include "R5ShaderCache.h"
#include "R5SurfaceContract.h"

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
#include <utility>

namespace xray::render::r5
{
namespace
{
constexpr char ValidationLayer[] = "VK_LAYER_KHRONOS_validation";
constexpr std::uint32_t EnumerationAttempts = 8;
constexpr bool GraphOnlyFrameOwnership = true;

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

alignas(4) constexpr std::uint32_t CanonicalDeferredStaticLmhFlatVertexSpirv[] = {
#include "Shaders/canonical_deffer_base_lmh_flat.vert.spv.inc"
};

alignas(4) constexpr std::uint32_t CanonicalDeferredStaticLmhFlatFragmentSpirv[] = {
#include "Shaders/canonical_deffer_base_lmh_flat.frag.spv.inc"
};

alignas(4) constexpr std::uint32_t CanonicalDeferredStaticFlatVertexSpirv[] = {
#include "Shaders/canonical_deffer_base_flat.vert.spv.inc"
};

alignas(4) constexpr std::uint32_t CanonicalDeferredStaticFlatFragmentSpirv[] = {
#include "Shaders/canonical_deffer_base_flat.frag.spv.inc"
};

constexpr VkDeviceSize DynamicUploadChunkSize = 256u * 1024u;
// Limits the number of textures and of materials.
constexpr std::uint32_t DescriptorCapacity = 8192;
constexpr std::uint32_t DeferredTransformsPerFrame = 65536;
constexpr std::uint32_t TreeConstantsPerFrame = 65536;
constexpr std::uint32_t LightConstantsPerFrame = 65536;
constexpr std::uint32_t SpotShadowLightsPerFrame = 4096;
constexpr std::uint32_t LocalLightStencilMarker = 2;
constexpr std::uint32_t LocalShadowMapExtent = 2048;
constexpr VkDeviceSize R4StaticGlobalsSize = 496;
constexpr VkDeviceSize R4ScreenResolutionOffset = 384;
constexpr std::uint32_t LuminancePassCount = 3;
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

bool r4_tree_pipeline_contract(R4MaterialRecipe recipe,
    R4TreePipelineContract& contract) noexcept
{
    switch (recipe)
    {
    case R4MaterialRecipe::TreeWind:
        contract = {
            .vertex = R4TreeVertexFamily::Wind,
            .fragment = R4TreeFragmentFamily::Opaque,
            .color_blend = false,
        };
        return true;
    case R4MaterialRecipe::TreeStatic:
        contract = {
            .vertex = R4TreeVertexFamily::Static,
            .fragment = R4TreeFragmentFamily::Opaque,
            .color_blend = false,
        };
        return true;
    case R4MaterialRecipe::TreeWindBlend:
        contract = {
            .vertex = R4TreeVertexFamily::Wind,
            .fragment = R4TreeFragmentFamily::AlphaTest,
            .color_blend = false,
        };
        return true;
    case R4MaterialRecipe::TreeStaticBlend:
        contract = {
            .vertex = R4TreeVertexFamily::Static,
            .fragment = R4TreeFragmentFamily::AlphaTest,
            .color_blend = false,
        };
        return true;
    default:
        return false;
    }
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
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof(message), format ? format : "", arguments);
    va_end(arguments);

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
    lighting_subpass_active_ = false;
    forward_subpass_active_ = false;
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
                VK_ERROR_INVALID_SHADER_NV,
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
        !supported_vulkan11.shaderDrawParameters ||
        !supported_vulkan13.shaderDemoteToHelperInvocation ||
        !supported_vulkan13.dynamicRendering ||
        !supported_vulkan13.synchronization2)
    {
        fail("vkCreateDevice", VK_ERROR_FEATURE_NOT_PRESENT,
            "R5 requires multi-draw indirect, indirect first-instance, shaderInt64, dualSrcBlend, shaderClipDistance, shaderDrawParameters, and Vulkan 1.3 dynamic rendering and synchronization");
        return false;
    }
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
            .dualSrcBlend = VK_TRUE,
            .multiDrawIndirect = VK_TRUE,
            .drawIndirectFirstInstance = VK_TRUE,
            .samplerAnisotropy =
                base_sampler_anisotropy_enabled_ ? VK_TRUE : VK_FALSE,
            .shaderClipDistance = VK_TRUE,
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
        "Enabled Vulkan features: descriptorIndexing, drawIndirectCount, timelineSemaphore, bufferDeviceAddress, shaderInt64");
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

  const std::array<VkDescriptorSetLayoutBinding, 17> deferred_bindings = {{
      {.binding = DeferredStaticResourceBinding::DynamicTransforms,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::StaticGlobals,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 4,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 5,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::BaseSampler,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::BaseTexture,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::LightmapTexture,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainMaskTexture,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainDetailTextureFirst + 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainDetailTextureFirst + 1,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainDetailTextureFirst + 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainDetailTextureFirst + 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainNormalTextureFirst + 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainNormalTextureFirst + 1,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainNormalTextureFirst + 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TerrainNormalTextureFirst + 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = DeferredStaticResourceBinding::TreeConstants,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
       .pImmutableSamplers = nullptr},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(deferred_bindings.size());
  layout_info.pBindings = deferred_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &deferred_static_layout_),
             "vkCreateDescriptorSetLayout(deferred static)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 14> surface_copy_bindings = {{
      {.binding = 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 4,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 24,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 25,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 27,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 28,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 30,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 33,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 42,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 43,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 44,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 46,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
      {.binding = 47,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
       .pImmutableSamplers = nullptr},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(surface_copy_bindings.size());
  layout_info.pBindings = surface_copy_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &surface_copy_layout_),
             "vkCreateDescriptorSetLayout(R4 combine)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 6> luminance_bindings = {{
      {.binding = 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 4,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 32,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 33,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 42,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(luminance_bindings.size());
  layout_info.pBindings = luminance_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &luminance_layout_),
             "vkCreateDescriptorSetLayout(R4 luminance)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 5>
      post_combine_bindings = {{
          {.binding = 2,
           .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
           .descriptorCount = 1,
           .stageFlags = VK_SHADER_STAGE_VERTEX_BIT |
               VK_SHADER_STAGE_FRAGMENT_BIT},
          {.binding = 4,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
           .descriptorCount = 1,
           .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
          {.binding = 31,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
           .descriptorCount = 1,
           .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
          {.binding = 32,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
           .descriptorCount = 1,
           .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
          {.binding = 42,
           .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
           .descriptorCount = 1,
           .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(post_combine_bindings.size());
  layout_info.pBindings = post_combine_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
          &post_combine_layout_),
          "vkCreateDescriptorSetLayout(R4 combine_2_NAA)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 9> point_light_bindings = {{
      {.binding = 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
      {.binding = 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 24,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 25,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 30,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 41,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 42,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 60,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(point_light_bindings.size());
  layout_info.pBindings = point_light_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &point_light_layout_),
             "vkCreateDescriptorSetLayout(R4 point light)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 11> spot_light_bindings = {{
      {.binding = 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 4,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 5,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 25,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 26,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 30,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 31,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 42,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 43,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 60,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(spot_light_bindings.size());
  layout_info.pBindings = spot_light_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &spot_light_layout_),
             "vkCreateDescriptorSetLayout(R4 spot light)"))
    return false;

  std::array<VkDescriptorSetLayoutBinding, 13>
      shadowed_spot_bindings = {};
  std::copy(spot_light_bindings.begin(), spot_light_bindings.end(),
      shadowed_spot_bindings.begin());
  shadowed_spot_bindings[0] = {
      .binding = 0,
      .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  shadowed_spot_bindings[11] = {
      .binding = 45,
      .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
  };
  shadowed_spot_bindings[12] = {
      .binding = 61,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
  };
  layout_info.bindingCount =
      static_cast<std::uint32_t>(shadowed_spot_bindings.size());
  layout_info.pBindings = shadowed_spot_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &shadowed_spot_layout_),
             "vkCreateDescriptorSetLayout(R4 shadowed spot light)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 4> sun_mask_bindings = {{
      {.binding = 2,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 25,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 41,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(sun_mask_bindings.size());
  layout_info.pBindings = sun_mask_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &sun_mask_layout_),
             "vkCreateDescriptorSetLayout(R4 sun mask)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 12> sun_light_bindings = {{
      {.binding = 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 3,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 4,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 6,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 25,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 26,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 30,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 31,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 42,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 43,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 45,
       .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 60,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
  }};
  // The remapped accum_sun vertex $Globals block occupies binding 61.
  std::array<VkDescriptorSetLayoutBinding, 13> complete_sun_light_bindings = {};
  std::copy(sun_light_bindings.begin(), sun_light_bindings.end(),
      complete_sun_light_bindings.begin());
  complete_sun_light_bindings.back() = {
      .binding = 61,
      .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
      .descriptorCount = 1,
      .stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
  };
  layout_info.bindingCount =
      static_cast<std::uint32_t>(complete_sun_light_bindings.size());
  layout_info.pBindings = complete_sun_light_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &sun_light_layout_),
             "vkCreateDescriptorSetLayout(R4 sun light)"))
    return false;

  const std::array<VkDescriptorSetLayoutBinding, 2> emissive_bindings = {{
      {.binding = 0,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
      {.binding = 60,
       .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = 1,
       .stageFlags = VK_SHADER_STAGE_VERTEX_BIT},
  }};
  layout_info.bindingCount =
      static_cast<std::uint32_t>(emissive_bindings.size());
  layout_info.pBindings = emissive_bindings.data();
  if (!check(vkCreateDescriptorSetLayout(device_, &layout_info, nullptr,
                                         &emissive_layout_),
             "vkCreateDescriptorSetLayout(R4 emissive)"))
    return false;

  const std::array<VkDescriptorPoolSize, 5> pool_sizes = {{
      {.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
       .descriptorCount = DescriptorCapacity},
      {.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
       .descriptorCount = DescriptorCapacity * 9},
      {.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
       .descriptorCount = DescriptorCapacity},
      {.type = VK_DESCRIPTOR_TYPE_SAMPLER,
       .descriptorCount = DescriptorCapacity * 4},
      {.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
       .descriptorCount = DescriptorCapacity * 13},
  }};
  VkDescriptorPoolCreateInfo pool_info = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
      .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
      .maxSets = DescriptorCapacity * 6,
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
  sampler_info.compareEnable = VK_TRUE;
  sampler_info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
  sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
  sampler_info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
  if (!check(vkCreateSampler(
          device_, &sampler_info, nullptr, &shadow_compare_sampler_),
          "vkCreateSampler(R4 shadow compare)"))
    return false;
  sampler_info.magFilter = VK_FILTER_LINEAR;
  sampler_info.minFilter = VK_FILTER_LINEAR;
  sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
  sampler_info.compareEnable = VK_FALSE;
  sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sampler_info.anisotropyEnable =
      base_sampler_anisotropy_enabled_ ? VK_TRUE : VK_FALSE;
  sampler_info.maxAnisotropy = base_sampler_anisotropy_;
  if (!check(vkCreateSampler(device_, &sampler_info, nullptr, &wrap_sampler_),
             "vkCreateSampler(wrap)"))
    return false;

  const VkDeviceSize alignment = std::max<VkDeviceSize>(
      1, physical_device_properties_.limits.minUniformBufferOffsetAlignment);
  deferred_transform_stride_ =
      align_up_saturated(sizeof(DeferredStaticTransformBlock), alignment);
  if (deferred_transform_stride_ == std::numeric_limits<VkDeviceSize>::max())
    return false;
  VkBufferCreateInfo buffer_info = {
      .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
      .size = deferred_transform_stride_ * DeferredTransformsPerFrame *
              FramesInFlight,
      .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
      .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
  };
  if (!check(vkCreateBuffer(device_, &buffer_info, nullptr,
                            &deferred_transform_buffer_),
             "vkCreateBuffer(deferred transforms)"))
    return false;
  if (!check(memory_allocator_.allocate_for_buffer(
                 deferred_transform_buffer_, R5VulkanMemoryUsage::Upload,
                 "deferred transforms", deferred_transform_memory_),
          "VMA allocate(deferred transforms)") ||
      !check(memory_allocator_.map(deferred_transform_memory_, &deferred_transform_mapped_),
          "vmaMapMemory(deferred transforms)"))
    return false;
  deferred_transform_memory_properties_ =
      deferred_transform_memory_.properties;

  const auto create_mapped_uniform_buffer =
      [&](VkDeviceSize size, const char* label, VkBuffer& buffer,
          R5VulkanAllocation& memory, void*& mapped,
          VkMemoryPropertyFlags& properties) noexcept {
        VkBufferCreateInfo tree_buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = size,
            .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        if (!check(vkCreateBuffer(device_, &tree_buffer_info, nullptr, &buffer),
                label))
            return false;
        if (!check(memory_allocator_.allocate_for_buffer(buffer,
                       R5VulkanMemoryUsage::Upload, label, memory), label) ||
            !check(memory_allocator_.map(memory, &mapped), label))
            return false;
        properties = memory.properties;
        return true;
      };
  tree_static_globals_stride_ =
      align_up_saturated(sizeof(R4StaticGlobalsBlock), alignment);
  tree_constants_stride_ =
      align_up_saturated(sizeof(TreeConstantsBlock), alignment);
  dynamic_light_stride_ =
      align_up_saturated(sizeof(DynamicLightBlock), alignment);
  combine_globals_stride_ =
      align_up_saturated(sizeof(CombineGlobalsBlock), alignment);
  post_combine_globals_stride_ =
      align_up_saturated(sizeof(PostCombineGlobalsBlock), alignment);
  luminance_vertex_globals_stride_ =
      align_up_saturated(R4StaticGlobalsSize, alignment);
  luminance_globals_stride_ =
      align_up_saturated(LuminanceGlobalsSize, alignment);
  if (tree_static_globals_stride_ ==
          std::numeric_limits<VkDeviceSize>::max() ||
      tree_constants_stride_ == std::numeric_limits<VkDeviceSize>::max() ||
      dynamic_light_stride_ == std::numeric_limits<VkDeviceSize>::max() ||
      combine_globals_stride_ == std::numeric_limits<VkDeviceSize>::max() ||
      post_combine_globals_stride_ ==
          std::numeric_limits<VkDeviceSize>::max() ||
      luminance_vertex_globals_stride_ ==
          std::numeric_limits<VkDeviceSize>::max() ||
      luminance_globals_stride_ ==
          std::numeric_limits<VkDeviceSize>::max() ||
      !create_mapped_uniform_buffer(
          tree_static_globals_stride_ *
              (FramesInFlight +
                  SpotShadowLightsPerFrame * FramesInFlight),
          "create R4 tree static globals", tree_static_globals_buffer_,
          tree_static_globals_memory_, tree_static_globals_mapped_,
          tree_static_globals_memory_properties_) ||
      !create_mapped_uniform_buffer(
          tree_constants_stride_ * TreeConstantsPerFrame * FramesInFlight,
          "create R4 tree constants", tree_constants_buffer_,
          tree_constants_memory_, tree_constants_mapped_,
          tree_constants_memory_properties_) ||
      !create_mapped_uniform_buffer(
          dynamic_light_stride_ * LightConstantsPerFrame * FramesInFlight,
          "create R4 dynamic-light constants", dynamic_light_buffer_,
          dynamic_light_memory_, dynamic_light_mapped_,
          dynamic_light_memory_properties_) ||
      !create_mapped_uniform_buffer(
          combine_globals_stride_ * FramesInFlight,
          "create R4 combine globals", combine_globals_buffer_,
          combine_globals_memory_, combine_globals_mapped_,
          combine_globals_memory_properties_) ||
      !create_mapped_uniform_buffer(
          post_combine_globals_stride_ * FramesInFlight,
          "create R4 combine_2_NAA globals",
          post_combine_globals_buffer_, post_combine_globals_memory_,
          post_combine_globals_mapped_,
          post_combine_globals_memory_properties_) ||
      !create_mapped_uniform_buffer(
          luminance_vertex_globals_stride_ * LuminancePassCount *
              FramesInFlight,
          "create R4 luminance vertex globals",
          luminance_vertex_globals_buffer_,
          luminance_vertex_globals_memory_,
          luminance_vertex_globals_mapped_,
          luminance_vertex_globals_memory_properties_) ||
      !create_mapped_uniform_buffer(
          luminance_globals_stride_ * FramesInFlight,
          "create R4 luminance globals", luminance_globals_buffer_,
          luminance_globals_memory_, luminance_globals_mapped_,
          luminance_globals_memory_properties_))
    return false;

  buffer_info.size = R4StaticGlobalsSize;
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
    constexpr std::uint32_t pixel = 0xffffffffu;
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
    if (!create_uploaded_buffer(&pixel, sizeof(pixel),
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
        .arrayLayers = 1,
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

    VkImage shadow = VK_NULL_HANDLE;
    R5VulkanAllocation shadow_memory = VK_NULL_HANDLE;
    VkImageView shadow_view = VK_NULL_HANDLE;
    VkCommandBuffer shadow_command = VK_NULL_HANDLE;
    VkFormatProperties shadow_format_properties = {};
    vkGetPhysicalDeviceFormatProperties(
        physical_device_, VK_FORMAT_D32_SFLOAT,
        &shadow_format_properties);
    const VkFormatFeatureFlags required_shadow_features =
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((shadow_format_properties.optimalTilingFeatures &
            required_shadow_features) != required_shadow_features)
    {
        emit(DiagnosticSeverity::Error, "create_neutral_light_texture",
            VK_ERROR_FORMAT_NOT_SUPPORTED,
            "D32 neutral shadow lacks sampled-image or transfer-destination support");
        return false;
    }
    const auto cleanup_shadow = [&]() noexcept {
        if (shadow_command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(
                device_, command_pool_, 1, &shadow_command);
        if (shadow_view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, shadow_view, nullptr);
        if (shadow != VK_NULL_HANDLE)
            vkDestroyImage(device_, shadow, nullptr);
        if (shadow_memory != VK_NULL_HANDLE)
            memory_allocator_.free(shadow_memory);
    };
    const VkImageCreateInfo shadow_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT,
        .extent = {.width = 1, .height = 1, .depth = 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    if (!check(vkCreateImage(
            device_, &shadow_info, nullptr, &shadow),
            "vkCreateImage(R4 neutral shadow)"))
        return false;
    if (!check(memory_allocator_.allocate_for_image(shadow,
            R5VulkanMemoryUsage::Device, "R4 neutral shadow",
            shadow_memory), "VMA allocate(R4 neutral shadow)"))
    {
        cleanup_shadow();
        return false;
    }
    if (!check(vkAllocateCommandBuffers(
            device_, &command_info, &shadow_command),
            "vkAllocateCommandBuffers(R4 neutral shadow)") ||
        !check(vkBeginCommandBuffer(shadow_command, &begin_info),
            "vkBeginCommandBuffer(R4 neutral shadow)"))
    {
        cleanup_shadow();
        return false;
    }
    VkImageMemoryBarrier shadow_barrier = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = shadow,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    vkCmdPipelineBarrier(shadow_command,
        VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
        &shadow_barrier);
    const VkClearDepthStencilValue neutral_depth = {
        .depth = 1.f,
        .stencil = 0,
    };
    vkCmdClearDepthStencilImage(shadow_command, shadow,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &neutral_depth, 1,
        &shadow_barrier.subresourceRange);
    shadow_barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    shadow_barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    shadow_barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    shadow_barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(shadow_command,
        VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        1, &shadow_barrier);
    if (!immediate_submit(shadow_command))
    {
        cleanup_shadow();
        return false;
    }
    vkFreeCommandBuffers(
        device_, command_pool_, 1, &shadow_command);
    shadow_command = VK_NULL_HANDLE;
    const VkImageViewCreateInfo shadow_view_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
        .image = shadow,
        .viewType = VK_IMAGE_VIEW_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT,
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    if (!check(vkCreateImageView(
            device_, &shadow_view_info, nullptr, &shadow_view),
            "vkCreateImageView(R4 neutral shadow)"))
    {
        cleanup_shadow();
        return false;
    }
    neutral_shadow_image_ = shadow;
    neutral_shadow_memory_ = shadow_memory;
    neutral_shadow_view_ = shadow_view;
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
  create_info.pSetLayouts = &deferred_static_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &deferred_static_pipeline_layout_),
             "vkCreatePipelineLayout(deferred static)"))
    return false;
  create_info.pSetLayouts = &surface_copy_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &surface_copy_pipeline_layout_),
             "vkCreatePipelineLayout(R4 combine)"))
    return false;
  create_info.pSetLayouts = &luminance_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &luminance_pipeline_layout_),
             "vkCreatePipelineLayout(R4 luminance)"))
    return false;
  create_info.pSetLayouts = &post_combine_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &post_combine_pipeline_layout_),
             "vkCreatePipelineLayout(R4 combine_2_NAA)"))
    return false;
  create_info.pSetLayouts = &point_light_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &point_light_pipeline_layout_),
             "vkCreatePipelineLayout(R4 point light)"))
    return false;
  create_info.pSetLayouts = &spot_light_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &spot_light_pipeline_layout_),
             "vkCreatePipelineLayout(R4 spot light)"))
    return false;
  create_info.pSetLayouts = &shadowed_spot_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &shadowed_spot_pipeline_layout_),
             "vkCreatePipelineLayout(R4 shadowed spot light)"))
    return false;
  create_info.pSetLayouts = &sun_mask_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &sun_mask_pipeline_layout_),
             "vkCreatePipelineLayout(R4 sun mask)"))
    return false;
  create_info.pSetLayouts = &sun_light_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &sun_light_pipeline_layout_),
             "vkCreatePipelineLayout(R4 sun light)"))
    return false;
  create_info.pSetLayouts = &emissive_layout_;
  if (!check(vkCreatePipelineLayout(device_, &create_info, nullptr,
                                    &emissive_pipeline_layout_),
             "vkCreatePipelineLayout(R4 emissive)"))
    return false;
  return true;
}

bool VulkanCore::allocate_spot_shadow_page_descriptors(
    VkImageView page_view,
    std::vector<VkDescriptorSet>& descriptor_sets)
{
    descriptor_sets.clear();
    if (images_.empty())
        return true;
    const auto& position_views = frame_resources_.views(
        R5FrameResource::PositionNormalMaterial);
    if (page_view == VK_NULL_HANDLE ||
        position_views.size() != images_.size())
    {
        return false;
    }
    descriptor_sets.resize(images_.size(), VK_NULL_HANDLE);
    const std::vector<VkDescriptorSetLayout> layouts(
        images_.size(), shadowed_spot_layout_);
    const VkDescriptorSetAllocateInfo allocation = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptor_pool_,
        .descriptorSetCount =
            static_cast<std::uint32_t>(layouts.size()),
        .pSetLayouts = layouts.data(),
    };
    if (!check(vkAllocateDescriptorSets(device_, &allocation,
            descriptor_sets.data()),
            "vkAllocateDescriptorSets(R4 shadow atlas page)"))
    {
        descriptor_sets.clear();
        return false;
    }
    const VkDescriptorBufferInfo light_transforms = {
        .buffer = deferred_transform_buffer_,
        .range = sizeof(DeferredStaticTransformBlock),
    };
    const VkDescriptorBufferInfo light_static_globals = {
        .buffer = tree_static_globals_buffer_,
        .range = sizeof(R4StaticGlobalsBlock),
    };
    const VkDescriptorBufferInfo dynamic_light = {
        .buffer = dynamic_light_buffer_,
        .range = sizeof(DynamicLightBlock),
    };
    const VkDescriptorBufferInfo spot_globals = {
        .buffer = tree_constants_buffer_,
        .range = sizeof(SpotLightGlobalsBlock),
    };
    const VkDescriptorBufferInfo light_volume_globals = {
        .buffer = tree_constants_buffer_,
        .range = sizeof(LightVolumeGlobalsBlock),
    };
    const VkDescriptorImageInfo shadow = {
        .imageView = page_view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const VkDescriptorImageInfo nofilter_sampler = {
        .sampler = point_clamp_sampler_,
    };
    const VkDescriptorImageInfo rtlinear_sampler = {
        .sampler = clamp_sampler_,
    };
    const VkDescriptorImageInfo material_sampler = {
        .sampler = clamp_sampler_,
    };
    const VkDescriptorImageInfo neutral_light = {
        .imageView = neutral_light_view_,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const VkDescriptorImageInfo material_lut = {
        .imageView = material_lut_view_,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const VkDescriptorImageInfo shadow_sampler = {
        .sampler = shadow_compare_sampler_,
    };
    for (std::size_t index = 0; index < descriptor_sets.size(); ++index)
    {
        const VkDescriptorImageInfo position = {
            .imageView = position_views[index],
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        const std::array<VkWriteDescriptorSet, 13> writes = {{
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &shadow},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 3,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &light_static_globals},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 4,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &nofilter_sampler},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 5,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &rtlinear_sampler},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 25,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &material_sampler},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 26,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &position},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 30,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &neutral_light},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 31,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &material_lut},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 42,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &dynamic_light},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 43,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &spot_globals},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 45,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &shadow_sampler},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 60,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &light_volume_globals},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor_sets[index], .dstBinding = 61,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &light_transforms},
        }};
        vkUpdateDescriptorSets(device_,
            static_cast<std::uint32_t>(writes.size()), writes.data(),
            0, nullptr);
    }
    return true;
}

bool VulkanCore::ensure_spot_shadow_pages(std::uint32_t page_count)
{
    if (page_count <= spot_shadow_pages_.size())
        return true;
    std::vector<SpotShadowPageResource> new_pages;
    std::vector<VkDescriptorSet> new_descriptors;
    const auto destroy_page = [this](SpotShadowPageResource& page) {
        if (page.query_pool != VK_NULL_HANDLE)
            vkDestroyQueryPool(device_, page.query_pool, nullptr);
        if (page.view != VK_NULL_HANDLE)
            vkDestroyImageView(device_, page.view, nullptr);
        if (page.image != VK_NULL_HANDLE)
            vkDestroyImage(device_, page.image, nullptr);
        if (page.memory != VK_NULL_HANDLE)
            memory_allocator_.free(page.memory);
        page = {};
    };
    const VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_D32_SFLOAT,
        .extent = {LocalShadowMapExtent, LocalShadowMapExtent, 1},
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
    };
    const VkQueryPoolCreateInfo query_info = {
        .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
        .queryType = VK_QUERY_TYPE_OCCLUSION,
        .queryCount = FramesInFlight,
    };
    while (spot_shadow_pages_.size() + new_pages.size() < page_count)
    {
        SpotShadowPageResource page;
        if (!check(vkCreateImage(device_, &image_info, nullptr,
                &page.image), "vkCreateImage(R4 shadow atlas page)"))
            break;
        if (!check(memory_allocator_.allocate_for_image(page.image,
                R5VulkanMemoryUsage::Device, "R4 shadow atlas page",
                page.memory), "VMA allocate(R4 shadow atlas page)"))
        {
            destroy_page(page);
            break;
        }
        const VkImageViewCreateInfo view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = page.image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = VK_FORMAT_D32_SFLOAT,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
                .levelCount = 1,
                .layerCount = 1,
            },
        };
        if (!check(vkCreateImageView(device_, &view_info, nullptr,
                &page.view),
                "vkCreateImageView(R4 shadow atlas page)") ||
            !check(vkCreateQueryPool(device_, &query_info, nullptr,
                &page.query_pool),
                "vkCreateQueryPool(R4 shadow atlas page)"))
        {
            destroy_page(page);
            break;
        }
        std::vector<VkDescriptorSet> page_descriptors;
        if (!allocate_spot_shadow_page_descriptors(
                page.view, page_descriptors))
        {
            destroy_page(page);
            break;
        }
        new_descriptors.insert(new_descriptors.end(),
            page_descriptors.begin(), page_descriptors.end());
        new_pages.push_back(page);
    }
    if (spot_shadow_pages_.size() + new_pages.size() != page_count)
    {
        if (!new_descriptors.empty())
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(new_descriptors.size()),
                new_descriptors.data());
        for (SpotShadowPageResource& page : new_pages)
            destroy_page(page);
        return false;
    }
    spot_shadow_pages_.insert(spot_shadow_pages_.end(),
        new_pages.begin(), new_pages.end());
    shadowed_spot_descriptor_sets_.insert(
        shadowed_spot_descriptor_sets_.end(),
        new_descriptors.begin(), new_descriptors.end());
    spot_shadow_query_reported_ = false;
    return true;
}

bool VulkanCore::create_spot_shadow_resources()
{
    VkFormatProperties properties = {};
    vkGetPhysicalDeviceFormatProperties(
        physical_device_, VK_FORMAT_D32_SFLOAT, &properties);
    const VkFormatFeatureFlags required_features =
        VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((properties.optimalTilingFeatures & required_features) !=
        required_features)
    {
        emit(DiagnosticSeverity::Error, "create_spot_shadow_resources",
            VK_ERROR_FORMAT_NOT_SUPPORTED,
            "D32 local shadow lacks depth-attachment or sampled-image support");
        return false;
    }

    if (!ensure_spot_shadow_pages(1))
        return false;

    VkShaderModule vertex_shader = VK_NULL_HANDLE;
    VkShaderModule model_aref_vertex_shader = VK_NULL_HANDLE;
    VkShaderModule static_vertex_shader = VK_NULL_HANDLE;
    VkShaderModule fragment_shader = VK_NULL_HANDLE;
    VkShaderModule static_aref_vertex_shader = VK_NULL_HANDLE;
    VkShaderModule static_aref_fragment_shader = VK_NULL_HANDLE;
    if (!create_shader_module("shadow_direct_model",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 local shadow vertex)",
            vertex_shader) ||
        !create_shader_module("shadow_direct_model_aref",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 alpha-tested model local shadow vertex)",
            model_aref_vertex_shader) ||
        !create_shader_module("shadow_direct_base",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 static local shadow vertex)",
            static_vertex_shader) ||
        !create_shader_module("dumb", R5ShaderStage::Fragment,
            nullptr, 0,
            "vkCreateShaderModule(R4 local shadow fragment)",
            fragment_shader) ||
        !create_shader_module("shadow_direct_base_aref",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 alpha-tested static local shadow vertex)",
            static_aref_vertex_shader) ||
        !create_shader_module("shadow_direct_base_aref",
            R5ShaderStage::Fragment, nullptr, 0,
            "vkCreateShaderModule(R4 alpha-tested static local shadow fragment)",
            static_aref_fragment_shader))
    {
        if (vertex_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(device_, vertex_shader, nullptr);
        if (model_aref_vertex_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(
                device_, model_aref_vertex_shader, nullptr);
        if (static_vertex_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(
                device_, static_vertex_shader, nullptr);
        if (fragment_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(device_, fragment_shader, nullptr);
        if (static_aref_vertex_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(
                device_, static_aref_vertex_shader, nullptr);
        if (static_aref_fragment_shader != VK_NULL_HANDLE)
            vkDestroyShaderModule(
                device_, static_aref_fragment_shader, nullptr);
        return false;
    }
    std::array<VkPipelineShaderStageCreateInfo, 2> shader_stages = {{
        {
            .sType =
                VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_VERTEX_BIT,
            .module = vertex_shader,
            .pName = "main",
        },
        {
            .sType =
                VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
            .module = fragment_shader,
            .pName = "main",
        },
    }};
    const VertexLayout shadow_layout = vertex_deferred_model_layout();
    const VkVertexInputBindingDescription vertex_binding = {
        .binding = 0,
        .stride = shadow_layout.stride,
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };
    std::array<VkVertexInputAttributeDescription,
        VertexLayout::MaxAttributes> vertex_attributes = {};
    for (std::uint32_t index = 0;
         index < shadow_layout.attribute_count; ++index)
    {
        vertex_attributes[index] = {
            .location = index,
            .binding = 0,
            .format = vertex_format(
                shadow_layout.attributes[index].format),
            .offset = shadow_layout.attributes[index].offset,
        };
    }
    const VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertex_binding,
        .vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(shadow_layout.attribute_count),
        .pVertexAttributeDescriptions = vertex_attributes.data(),
    };
    const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    const VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1,
        .scissorCount = 1,
    };
    const VkPipelineRasterizationStateCreateInfo rasterization = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_BACK_BIT,
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .lineWidth = 1.f,
    };
    const VkPipelineMultisampleStateCreateInfo multisample = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };
    const VkPipelineDepthStencilStateCreateInfo depth_stencil = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE,
        .depthWriteEnable = VK_TRUE,
        .depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
    };
    const VkPipelineColorBlendStateCreateInfo blend = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
    };
    const std::array<VkDynamicState, 2> dynamic_states = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    const VkPipelineDynamicStateCreateInfo dynamic = {
        .sType =
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount =
            static_cast<std::uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data(),
    };
    const VkPipelineRenderingCreateInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT,
    };
    const VkGraphicsPipelineCreateInfo pipeline_info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &rendering,
        .stageCount = static_cast<std::uint32_t>(
            shader_stages.size()),
        .pStages = shader_stages.data(),
        .pVertexInputState = &vertex_input,
        .pInputAssemblyState = &input_assembly,
        .pViewportState = &viewport,
        .pRasterizationState = &rasterization,
        .pMultisampleState = &multisample,
        .pDepthStencilState = &depth_stencil,
        .pColorBlendState = &blend,
        .pDynamicState = &dynamic,
        .layout = emissive_pipeline_layout_,
    };
    const VkResult pipeline_result = vkCreateGraphicsPipelines(
        device_, pipeline_cache_, 1, &pipeline_info, nullptr,
        &spot_shadow_pipeline_);
    shader_stages[0].module = model_aref_vertex_shader;
    shader_stages[1].module = static_aref_fragment_shader;
    VkGraphicsPipelineCreateInfo model_aref_pipeline_info =
        pipeline_info;
    model_aref_pipeline_info.pStages = shader_stages.data();
    model_aref_pipeline_info.layout =
        deferred_static_pipeline_layout_;
    const VkResult model_aref_pipeline_result =
        pipeline_result == VK_SUCCESS ?
        vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &model_aref_pipeline_info, nullptr,
            &spot_shadow_model_aref_pipeline_) :
        pipeline_result;
    shader_stages[0].module = static_vertex_shader;
    shader_stages[1].module = fragment_shader;
    const VkVertexInputBindingDescription static_vertex_binding = {
        .binding = 0,
        .stride = sizeof(VertexDeferredStaticLmh),
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };
    const VkVertexInputAttributeDescription
        static_vertex_attribute = {
            .location = 0,
            .binding = 0,
            .format = VK_FORMAT_R32G32B32_SFLOAT,
            .offset = 0,
        };
    VkPipelineVertexInputStateCreateInfo static_vertex_input =
        vertex_input;
    static_vertex_input.pVertexBindingDescriptions =
        &static_vertex_binding;
    static_vertex_input.vertexAttributeDescriptionCount = 1;
    static_vertex_input.pVertexAttributeDescriptions =
        &static_vertex_attribute;
    VkGraphicsPipelineCreateInfo static_pipeline_info = pipeline_info;
    static_pipeline_info.pVertexInputState = &static_vertex_input;
    const VkResult static_pipeline_result =
        pipeline_result == VK_SUCCESS ?
        vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &static_pipeline_info, nullptr,
            &spot_shadow_static_pipeline_) :
        pipeline_result;
    shader_stages[0].module = static_aref_vertex_shader;
    shader_stages[1].module = static_aref_fragment_shader;
    const std::array<VkVertexInputAttributeDescription, 4>
        static_aref_vertex_attributes = {{
            {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
            {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 20},
            {3, 0, VK_FORMAT_R16G16_SINT, 24},
            {4, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        }};
    VkPipelineVertexInputStateCreateInfo static_aref_vertex_input =
        static_vertex_input;
    static_aref_vertex_input.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(
            static_aref_vertex_attributes.size());
    static_aref_vertex_input.pVertexAttributeDescriptions =
        static_aref_vertex_attributes.data();
    VkGraphicsPipelineCreateInfo static_aref_pipeline_info =
        static_pipeline_info;
    static_aref_pipeline_info.pStages = shader_stages.data();
    static_aref_pipeline_info.pVertexInputState =
        &static_aref_vertex_input;
    static_aref_pipeline_info.layout =
        deferred_static_pipeline_layout_;
    const VkResult static_aref_pipeline_result =
        static_pipeline_result == VK_SUCCESS ?
        vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &static_aref_pipeline_info, nullptr,
            &spot_shadow_static_aref_pipeline_) :
        static_pipeline_result;
    const VertexLayout tree_layout = vertex_tree_layout();
    const VkVertexInputBindingDescription tree_vertex_binding = {
        .binding = 0,
        .stride = tree_layout.stride,
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
    };
    std::array<VkVertexInputAttributeDescription,
        VertexLayout::MaxAttributes> tree_vertex_attributes = {};
    for (std::uint32_t index = 0;
         index < tree_layout.attribute_count; ++index)
    {
        tree_vertex_attributes[index] = {
            .location = index,
            .binding = 0,
            .format = vertex_format(
                tree_layout.attributes[index].format),
            .offset = tree_layout.attributes[index].offset,
        };
    }
    VkPipelineVertexInputStateCreateInfo tree_vertex_input =
        static_vertex_input;
    tree_vertex_input.pVertexBindingDescriptions =
        &tree_vertex_binding;
    tree_vertex_input.vertexAttributeDescriptionCount = 1;
    tree_vertex_input.pVertexAttributeDescriptions =
        tree_vertex_attributes.data();
    const std::array<VkVertexInputAttributeDescription, 2>
        tree_aref_vertex_attributes = {{
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R16G16B16A16_SINT, 24},
        }};
    VkPipelineVertexInputStateCreateInfo tree_aref_vertex_input =
        tree_vertex_input;
    tree_aref_vertex_input.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(
            tree_aref_vertex_attributes.size());
    tree_aref_vertex_input.pVertexAttributeDescriptions =
        tree_aref_vertex_attributes.data();
    VkGraphicsPipelineCreateInfo tree_pipeline_info =
        static_pipeline_info;
    tree_pipeline_info.pVertexInputState = &tree_vertex_input;
    tree_pipeline_info.layout = deferred_static_pipeline_layout_;
    const auto create_tree_shadow_pipeline =
        [&](std::string_view vertex_name, VkShaderModule tree_fragment,
            bool alpha_tested, VkPipeline& destination,
            const char* operation) {
            VkShaderModule tree_vertex = VK_NULL_HANDLE;
            if (!create_shader_module(vertex_name,
                    R5ShaderStage::Vertex, nullptr, 0,
                    operation, tree_vertex))
            {
                return false;
            }
            shader_stages[0].module = tree_vertex;
            shader_stages[1].module = tree_fragment;
            tree_pipeline_info.pStages = shader_stages.data();
            tree_pipeline_info.pVertexInputState = alpha_tested ?
                &tree_aref_vertex_input : &tree_vertex_input;
            const VkResult result = vkCreateGraphicsPipelines(
                device_, pipeline_cache_, 1, &tree_pipeline_info,
                nullptr, &destination);
            vkDestroyShaderModule(device_, tree_vertex, nullptr);
            return result == VK_SUCCESS || check(result, operation);
        };
    const bool tree_pipelines_created =
        static_aref_pipeline_result == VK_SUCCESS &&
        create_tree_shadow_pipeline("shadow_direct_tree",
            fragment_shader, false, spot_shadow_tree_pipelines_[0],
            "vkCreateGraphicsPipelines(R4 wind tree local shadow)") &&
        create_tree_shadow_pipeline("shadow_direct_tree_s",
            fragment_shader, false, spot_shadow_tree_pipelines_[1],
            "vkCreateGraphicsPipelines(R4 static tree local shadow)") &&
        create_tree_shadow_pipeline("shadow_direct_tree_aref",
            static_aref_fragment_shader, true,
            spot_shadow_tree_pipelines_[2],
            "vkCreateGraphicsPipelines(R4 alpha-tested wind tree local shadow)") &&
        create_tree_shadow_pipeline("shadow_direct_tree_s_aref",
            static_aref_fragment_shader, true,
            spot_shadow_tree_pipelines_[3],
            "vkCreateGraphicsPipelines(R4 alpha-tested static tree local shadow)");
    vkDestroyShaderModule(
        device_, static_aref_fragment_shader, nullptr);
    vkDestroyShaderModule(
        device_, static_aref_vertex_shader, nullptr);
    vkDestroyShaderModule(device_, fragment_shader, nullptr);
    vkDestroyShaderModule(device_, static_vertex_shader, nullptr);
    vkDestroyShaderModule(
        device_, model_aref_vertex_shader, nullptr);
    vkDestroyShaderModule(device_, vertex_shader, nullptr);
    if (!check(pipeline_result,
            "vkCreateGraphicsPipelines(R4 model local shadow)") ||
        !check(model_aref_pipeline_result,
            "vkCreateGraphicsPipelines(R4 alpha-tested model local shadow)") ||
        !check(static_pipeline_result,
            "vkCreateGraphicsPipelines(R4 static local shadow)") ||
        !check(static_aref_pipeline_result,
            "vkCreateGraphicsPipelines(R4 alpha-tested static local shadow)") ||
        !tree_pipelines_created)
    {
        return false;
    }
    const VkCommandBufferAllocateInfo command_info = {
        .sType =
            VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = command_pool_,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = FramesInFlight,
    };
    if (!check(vkAllocateCommandBuffers(device_, &command_info,
            spot_shadow_command_buffers_.data()),
            "vkAllocateCommandBuffers(R4 local shadow)"))
    {
        spot_shadow_command_buffers_.fill(VK_NULL_HANDLE);
        return false;
    }
    const VkFenceCreateInfo fence_info = {
        .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
    };
    for (VkFence& fence : spot_shadow_fences_)
    {
        if (!check(vkCreateFence(device_, &fence_info, nullptr, &fence),
                "vkCreateFence(R4 local shadow)"))
        {
            return false;
        }
    }
    return true;
}

void VulkanCore::set_frame_profile_cpu(
    FrameProfileStage stage, double milliseconds) noexcept
{
    FrameProfileSample& sample = frame_profiles_[frame_index_];
    const std::size_t index = static_cast<std::size_t>(stage);
    sample.cpu_ms[index] += milliseconds;
    sample.cpu_present[index] = true;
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
                const std::uint64_t begin = timestamps[node_sample.query_index];
                const std::uint64_t end = timestamps[node_sample.query_index + 1];
                const double gpu_ms = static_cast<double>(end - begin) *
                    physical_device_properties_.limits.timestampPeriod / 1'000'000.0;
                metric->gpu.total_ms += gpu_ms;
                metric->gpu.maximum_ms = std::max(metric->gpu.maximum_ms, gpu_ms);
                ++metric->gpu.samples;
                detail::update_frame_statistics_metric(displayed->gpu, gpu_ms);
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
    frame_profile_gpu_enabled_ = graphics_family_ < queue_families.size() &&
        queue_families[graphics_family_].timestampValidBits != 0 &&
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

void VulkanCore::destroy_mesh_resource(MeshResource& mesh) noexcept
{
    if (device_ != VK_NULL_HANDLE && mesh.index_buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device_, mesh.index_buffer, nullptr);
    if (device_ != VK_NULL_HANDLE && mesh.index_memory != VK_NULL_HANDLE)
        memory_allocator_.free(mesh.index_memory);
    if (device_ != VK_NULL_HANDLE && mesh.vertex_buffer != VK_NULL_HANDLE)
        vkDestroyBuffer(device_, mesh.vertex_buffer, nullptr);
    if (device_ != VK_NULL_HANDLE && mesh.vertex_memory != VK_NULL_HANDLE)
        memory_allocator_.free(mesh.vertex_memory);
    mesh.vertex_buffer = VK_NULL_HANDLE;
    mesh.vertex_memory = VK_NULL_HANDLE;
    mesh.index_buffer = VK_NULL_HANDLE;
    mesh.index_memory = VK_NULL_HANDLE;
    mesh.attributes = {};
    mesh.vertex_stride = 0;
    mesh.attribute_count = 0;
    mesh.index_format = IndexFormat::Uint32;
    mesh.vertex_count = 0;
    mesh.index_count = 0;
    mesh.index_bytes.clear();
    const std::uint64_t reclaimed =
        canonical_geometry_arena_.release(mesh.canonical_addresses);
    if (reclaimed != 0)
    {
        const auto arena = canonical_geometry_arena_.statistics();
        emit(DiagnosticSeverity::Info, "XRAY_R5_GEOMETRY_ARENA", VK_SUCCESS,
            "Reclaimed %.1f MiB of unused geometry memory; %u chunks, %.1f MiB remain",
            static_cast<double>(reclaimed) / (1024.0 * 1024.0),
            arena.device.chunk_count,
            static_cast<double>(arena.device.allocated_bytes) / (1024.0 * 1024.0));
    }
    mesh.canonical_addresses = {};
    mesh.occupied = false;
}

bool VulkanCore::create_luminance_resources()
{
    destroy_luminance_resources();
    if (!luminance_supported_ || images_.empty() ||
        luminance_layout_ == VK_NULL_HANDLE ||
        luminance_pipeline_layout_ == VK_NULL_HANDLE)
        return !luminance_supported_;

    const auto create_image = [&](std::uint32_t width, std::uint32_t height,
                                  VkFormat format,
                                  LuminanceImage& target) noexcept {
        const VkImageCreateInfo image_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                VK_IMAGE_USAGE_SAMPLED_BIT |
                VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        if (!check(vkCreateImage(
                device_, &image_info, nullptr, &target.image),
                "vkCreateImage(R4 luminance)"))
            return false;
        if (!check(memory_allocator_.allocate_for_image(target.image,
                R5VulkanMemoryUsage::Device, "R4 luminance", target.memory),
                "VMA allocate(R4 luminance)"))
            return false;
        const VkImageViewCreateInfo view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = target.image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = format,
            .components = {
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY,
                VK_COMPONENT_SWIZZLE_IDENTITY},
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .levelCount = 1,
                .layerCount = 1},
        };
        return check(vkCreateImageView(
            device_, &view_info, nullptr, &target.view),
            "vkCreateImageView(R4 luminance)");
    };

    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
    {
        if (!create_image(64, 64, VK_FORMAT_R16G16B16A16_SFLOAT,
                luminance_64_[frame]) ||
            !create_image(8, 8, VK_FORMAT_R16G16B16A16_SFLOAT,
                luminance_8_[frame]) ||
            !create_image(1, 1, VK_FORMAT_R32_SFLOAT,
                luminance_history_[frame][0]) ||
            !create_image(1, 1, VK_FORMAT_R32_SFLOAT,
                luminance_history_[frame][1]))
            return false;
    }

    VkCommandBuffer init_command = VK_NULL_HANDLE;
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
            device_, &command_info, &init_command),
            "vkAllocateCommandBuffers(R4 luminance init)") ||
        !check(vkBeginCommandBuffer(init_command, &begin_info),
            "vkBeginCommandBuffer(R4 luminance init)"))
        return false;
    std::array<VkImageMemoryBarrier, FramesInFlight * 4> barriers = {};
    std::size_t barrier_count = 0;
    const auto append_barrier = [&](VkImage image) {
        barriers[barrier_count++] = {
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
                .layerCount = 1},
        };
    };
    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
    {
        append_barrier(luminance_64_[frame].image);
        append_barrier(luminance_8_[frame].image);
        append_barrier(luminance_history_[frame][0].image);
        append_barrier(luminance_history_[frame][1].image);
    }
    vkCmdPipelineBarrier(init_command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
        static_cast<std::uint32_t>(barrier_count), barriers.data());
    const VkClearColorValue zero = {{0.f, 0.f, 0.f, 0.f}};
    const VkClearColorValue half = {{0.5f, 0.5f, 0.5f, 0.5f}};
    const VkImageSubresourceRange range = {
        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
        .levelCount = 1,
        .layerCount = 1,
    };
    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
    {
        vkCmdClearColorImage(init_command, luminance_64_[frame].image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        vkCmdClearColorImage(init_command, luminance_8_[frame].image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        for (const LuminanceImage& history : luminance_history_[frame])
            vkCmdClearColorImage(init_command, history.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &half, 1, &range);
    }
    for (VkImageMemoryBarrier& barrier : barriers)
    {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    vkCmdPipelineBarrier(init_command, VK_PIPELINE_STAGE_TRANSFER_BIT,
        VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
        static_cast<std::uint32_t>(barrier_count), barriers.data());
    const bool initialized = immediate_submit(init_command);
    vkFreeCommandBuffers(device_, command_pool_, 1, &init_command);
    if (!initialized)
        return false;

    struct BuildVertex
    {
        float position[4];
        float uv[4][2];
    };
    struct FilterVertex
    {
        float position[4];
        float uv[8][4];
    };
    const auto build_vertices = []() {
        std::array<BuildVertex, 4> vertices = {};
        const std::array<std::array<float, 2>, 4> corners = {{
            {{-0.5f, 63.5f}}, {{-0.5f, -0.5f}},
            {{63.5f, 63.5f}}, {{63.5f, -0.5f}},
        }};
        const std::array<std::array<float, 2>, 4> offsets = {{
            {{0.25f / 64.f, 0.25f / 64.f}},
            {{0.75f / 64.f, 0.25f / 64.f}},
            {{0.25f / 64.f, 0.75f / 64.f}},
            {{0.75f / 64.f, 0.75f / 64.f}},
        }};
        for (std::size_t vertex = 0; vertex < vertices.size(); ++vertex)
        {
            const bool right = vertex >= 2;
            const bool bottom = vertex == 0 || vertex == 2;
            vertices[vertex].position[0] = corners[vertex][0];
            vertices[vertex].position[1] = corners[vertex][1];
            vertices[vertex].position[3] = 1.f;
            for (std::size_t sample = 0; sample < offsets.size(); ++sample)
            {
                vertices[vertex].uv[sample][0] =
                    offsets[sample][0] + (right ? 1.f : 0.f);
                vertices[vertex].uv[sample][1] =
                    offsets[sample][1] + (bottom ? 1.f : 0.f);
            }
        }
        return vertices;
    };
    const auto filter_vertices = [](float source, float target) {
        std::array<FilterVertex, 4> vertices = {};
        std::array<std::array<float, 2>, 16> offsets = {};
        for (int sample = 0; sample < 16; ++sample)
        {
            offsets[sample] = {
                static_cast<float>((sample * 2 + 1) % 8) / source,
                static_cast<float>((sample / 4) * 2 + 1) / source,
            };
        }
        for (std::size_t vertex = 0; vertex < vertices.size(); ++vertex)
        {
            const bool right = vertex >= 2;
            const bool bottom = vertex == 0 || vertex == 2;
            vertices[vertex].position[0] =
                (right ? target : 0.f) - 0.5f;
            vertices[vertex].position[1] =
                (bottom ? target : 0.f) - 0.5f;
            vertices[vertex].position[3] = 1.f;
            for (std::size_t sample = 0; sample < 8; ++sample)
            {
                vertices[vertex].uv[sample][0] =
                    offsets[sample][0] + (right ? 1.f : 0.f);
                vertices[vertex].uv[sample][1] =
                    offsets[sample][1] + (bottom ? 1.f : 0.f);
                vertices[vertex].uv[sample][2] =
                    offsets[sample + 8][1] + (bottom ? 1.f : 0.f);
                vertices[vertex].uv[sample][3] =
                    offsets[sample + 8][0] + (right ? 1.f : 0.f);
            }
        }
        return vertices;
    };
    const auto build = build_vertices();
    const std::array<std::array<FilterVertex, 4>, 2> filters = {{
        filter_vertices(64.f, 8.f),
        filter_vertices(8.f, 1.f),
    }};
    if (!create_uploaded_buffer(build.data(), sizeof(build),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, "R4 luminance build quad",
            luminance_build_vertex_buffer_,
            luminance_build_vertex_memory_) ||
        !create_uploaded_buffer(filters.data(), sizeof(filters),
            VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, "R4 luminance filter quads",
            luminance_filter_vertex_buffer_,
            luminance_filter_vertex_memory_))
        return false;

    VkShaderModule build_vs = VK_NULL_HANDLE;
    VkShaderModule filter_vs = VK_NULL_HANDLE;
    std::array<VkShaderModule, 3> fragments = {};
    if (!create_shader_module("stub_notransform_build",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 luminance build vertex)", build_vs) ||
        !create_shader_module("stub_notransform_filter",
            R5ShaderStage::Vertex, nullptr, 0,
            "vkCreateShaderModule(R4 luminance filter vertex)", filter_vs) ||
        !create_shader_module("bloom_luminance_1",
            R5ShaderStage::Fragment, nullptr, 0,
            "vkCreateShaderModule(R4 luminance 64 fragment)", fragments[0]) ||
        !create_shader_module("bloom_luminance_2",
            R5ShaderStage::Fragment, nullptr, 0,
            "vkCreateShaderModule(R4 luminance 8 fragment)", fragments[1]) ||
        !create_shader_module("bloom_luminance_3",
            R5ShaderStage::Fragment, nullptr, 0,
            "vkCreateShaderModule(R4 luminance adapt fragment)", fragments[2]))
    {
        if (build_vs) vkDestroyShaderModule(device_, build_vs, nullptr);
        if (filter_vs) vkDestroyShaderModule(device_, filter_vs, nullptr);
        for (VkShaderModule fragment : fragments)
            if (fragment) vkDestroyShaderModule(device_, fragment, nullptr);
        return false;
    }

    std::array<VkPipelineShaderStageCreateInfo, 2> stages = {{
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = build_vs,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fragments[0],
         .pName = "main"},
    }};
    const VkVertexInputBindingDescription build_binding = {
        .binding = 0, .stride = sizeof(BuildVertex),
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
    std::array<VkVertexInputAttributeDescription, 9> attributes = {};
    attributes[0] = {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
    for (std::uint32_t index = 0; index < 4; ++index)
        attributes[index + 1] = {
            index + 1, 0, VK_FORMAT_R32G32_SFLOAT,
            static_cast<std::uint32_t>(
                offsetof(BuildVertex, uv) + index * sizeof(float) * 2)};
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &build_binding,
        .vertexAttributeDescriptionCount = 5,
        .pVertexAttributeDescriptions = attributes.data(),
    };
    const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP};
    const VkPipelineViewportStateCreateInfo viewport_state = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1};
    const VkPipelineRasterizationStateCreateInfo rasterization = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL,
        .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_CLOCKWISE,
        .lineWidth = 1.f};
    const VkPipelineMultisampleStateCreateInfo multisample = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    const VkPipelineColorBlendAttachmentState blend_attachment = {
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
            VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT};
    const VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &blend_attachment};
    const std::array<VkDynamicState, 2> dynamic_states = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamic = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount =
            static_cast<std::uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data()};
    VkFormat color_format = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkPipelineRenderingCreateInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
        .colorAttachmentCount = 1,
        .pColorAttachmentFormats = &color_format};
    VkGraphicsPipelineCreateInfo pipeline = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .pNext = &rendering,
        .stageCount = static_cast<std::uint32_t>(stages.size()),
        .pStages = stages.data(),
        .pVertexInputState = &vertex_input,
        .pInputAssemblyState = &input_assembly,
        .pViewportState = &viewport_state,
        .pRasterizationState = &rasterization,
        .pMultisampleState = &multisample,
        .pColorBlendState = &blend,
        .pDynamicState = &dynamic,
        .layout = luminance_pipeline_layout_};
    VkResult result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
        &pipeline, nullptr, &luminance_64_pipeline_);
    const VkVertexInputBindingDescription filter_binding = {
        .binding = 0, .stride = sizeof(FilterVertex),
        .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
    for (std::uint32_t index = 0; index < 8; ++index)
        attributes[index + 1] = {
            index + 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
            static_cast<std::uint32_t>(
                offsetof(FilterVertex, uv) + index * sizeof(float) * 4)};
    vertex_input.pVertexBindingDescriptions = &filter_binding;
    vertex_input.vertexAttributeDescriptionCount = 9;
    stages[0].module = filter_vs;
    stages[1].module = fragments[1];
    if (result == VK_SUCCESS)
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline, nullptr, &luminance_8_pipeline_);
    stages[1].module = fragments[2];
    color_format = VK_FORMAT_R32_SFLOAT;
    if (result == VK_SUCCESS)
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline, nullptr, &luminance_adapt_pipeline_);
    vkDestroyShaderModule(device_, build_vs, nullptr);
    vkDestroyShaderModule(device_, filter_vs, nullptr);
    for (VkShaderModule fragment : fragments)
        vkDestroyShaderModule(device_, fragment, nullptr);
    if (result != VK_SUCCESS)
        return check(result, "vkCreateGraphicsPipelines(R4 luminance)");

    const std::size_t descriptor_count =
        images_.size() + FramesInFlight * 2;
    std::vector<VkDescriptorSetLayout> layouts(
        descriptor_count, luminance_layout_);
    std::vector<VkDescriptorSet> sets(descriptor_count, VK_NULL_HANDLE);
    const VkDescriptorSetAllocateInfo allocation = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool = descriptor_pool_,
        .descriptorSetCount = static_cast<std::uint32_t>(sets.size()),
        .pSetLayouts = layouts.data(),
    };
    if (!check(vkAllocateDescriptorSets(
            device_, &allocation, sets.data()),
            "vkAllocateDescriptorSets(R4 luminance)"))
        return false;
    luminance_64_descriptor_sets_.assign(
        sets.begin(), sets.begin() + images_.size());
    auto set = sets.begin() + images_.size();
    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
        luminance_8_descriptor_sets_[frame] = *set++;
    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
        luminance_adapt_descriptor_sets_[frame] = *set++;

    const VkDescriptorBufferInfo vertex_globals = {
        .buffer = luminance_vertex_globals_buffer_,
        .range = R4StaticGlobalsSize};
    const VkDescriptorBufferInfo globals = {
        .buffer = luminance_globals_buffer_,
        .range = LuminanceGlobalsSize};
    const VkDescriptorImageInfo nofilter = {.sampler = point_clamp_sampler_};
    const VkDescriptorImageInfo linear = {.sampler = clamp_sampler_};
    const auto write_set = [&](VkDescriptorSet descriptor,
                               VkImageView source,
                               VkImageView history) {
        const VkDescriptorImageInfo source_info = {
            .imageView = source,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo history_info = {
            .imageView = history,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const std::array<VkWriteDescriptorSet, 6> writes = {{
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 2, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &vertex_globals},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 3, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &nofilter},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 4, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &linear},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 32, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &source_info},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 33, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &history_info},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .dstSet = descriptor, .dstBinding = 42, .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pBufferInfo = &globals},
        }};
        vkUpdateDescriptorSets(device_,
            static_cast<std::uint32_t>(writes.size()), writes.data(),
            0, nullptr);
    };
    const auto& swapchain_views =
        frame_resources_.views(R5FrameResource::SceneColor);
    for (std::size_t index = 0; index < swapchain_views.size(); ++index)
        write_set(luminance_64_descriptor_sets_[index],
            swapchain_views[index], luminance_history_[0][0].view);
    for (std::uint32_t frame = 0; frame < FramesInFlight; ++frame)
    {
        write_set(luminance_8_descriptor_sets_[frame],
            luminance_64_[frame].view,
            luminance_history_[frame][0].view);
        write_set(luminance_adapt_descriptor_sets_[frame],
            luminance_8_[frame].view,
            luminance_history_[frame][0].view);
    }
    luminance_history_source_.fill(0);
    luminance_adapt_factor_ = 0.5f;
    emit(DiagnosticSeverity::Info, "XRAY_R5_LUMINANCE", VK_SUCCESS,
        "R4 luminance chain enabled: composed scene -> 64x64 -> 8x8 -> 1x1");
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
    R5CompiledFrameRecipe new_frame_recipe;
    std::string frame_recipe_diagnostics;
    if (!compile_r5_frame_recipe(new_frame_recipe_description,
            new_frame_recipe, frame_recipe_diagnostics))
    {
        return fail("create_swapchain", VK_ERROR_INITIALIZATION_FAILED,
            frame_recipe_diagnostics.c_str());
    }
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
    VkFormatProperties luminance_history_properties = {};
    vkGetPhysicalDeviceFormatProperties(physical_device_, VK_FORMAT_R32_SFLOAT,
        &luminance_history_properties);
    const VkFormatFeatureFlags luminance_history_required =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
        VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    const bool luminance_supported =
        (luminance_history_properties.optimalTilingFeatures &
            luminance_history_required) == luminance_history_required;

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
    std::vector<VkImage> new_scene_color_images;
    std::vector<R5VulkanAllocation> new_scene_color_memories;
    std::vector<VkImageView> new_scene_color_views;
    std::vector<VkImage> new_gbuffer_position_images;
    std::vector<R5VulkanAllocation> new_gbuffer_position_memories;
    std::vector<VkImageView> new_gbuffer_position_views;
    std::vector<VkImage> new_gbuffer_albedo_images;
    std::vector<R5VulkanAllocation> new_gbuffer_albedo_memories;
    std::vector<VkImageView> new_gbuffer_albedo_views;
    std::vector<VkImage> new_light_accumulator_images;
    std::vector<R5VulkanAllocation> new_light_accumulator_memories;
    std::vector<VkImageView> new_light_accumulator_views;
    std::vector<VkImage> new_depth_images;
    std::vector<R5VulkanAllocation> new_depth_memories;
    std::vector<VkImageView> new_depth_views;
    VkRenderPass new_render_pass = VK_NULL_HANDLE;
    VkPipeline new_surface_copy_pipeline = VK_NULL_HANDLE;
    VkPipeline new_post_combine_pipeline = VK_NULL_HANDLE;
    VkPipeline new_point_light_pipeline = VK_NULL_HANDLE;
    VkPipeline new_reflected_light_pipeline = VK_NULL_HANDLE;
    VkPipeline new_spot_light_pipeline = VK_NULL_HANDLE;
    VkPipeline new_shadowed_spot_light_pipeline = VK_NULL_HANDLE;
    VkPipeline new_light_mask_back_pipeline = VK_NULL_HANDLE;
    VkPipeline new_light_mask_front_pipeline = VK_NULL_HANDLE;
    VkPipeline new_sun_mask_pipeline = VK_NULL_HANDLE;
    VkPipeline new_sun_light_pipeline = VK_NULL_HANDLE;
    std::array<VkPipeline, 3> new_emissive_pipelines = {};
    VkBuffer new_surface_copy_vertex_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation new_surface_copy_vertex_memory = VK_NULL_HANDLE;
    VkBuffer new_post_combine_vertex_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation new_post_combine_vertex_memory = VK_NULL_HANDLE;
    VkBuffer new_sun_volume_vertex_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation new_sun_volume_vertex_memory = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> new_surface_copy_descriptor_sets;
    std::vector<VkDescriptorSet> new_post_combine_descriptor_sets;
    std::vector<VkDescriptorSet> new_point_light_descriptor_sets;
    std::vector<VkDescriptorSet> new_spot_light_descriptor_sets;
    std::vector<VkDescriptorSet> new_shadowed_spot_descriptor_sets;
    std::vector<VkDescriptorSet> new_sun_mask_descriptor_sets;
    std::vector<VkDescriptorSet> new_sun_light_descriptor_sets;
    std::vector<VkDescriptorSet> new_emissive_descriptor_sets;
    VkPipeline new_pipeline = VK_NULL_HANDLE;
    VkPipeline new_sampled_opaque_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_static_lmh_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_static_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_static_lmh_aref_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_static_aref_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_static_terrain_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_model_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_model_aref_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_tree_wind_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_tree_static_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_tree_wind_blend_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_tree_static_blend_flat_pipeline = VK_NULL_HANDLE;
    VkPipeline new_deferred_lod_pipeline = VK_NULL_HANDLE;
    std::array<VkPipeline, 2> new_ui_pipelines = {};
    std::vector<VkFramebuffer> new_framebuffers;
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
        for (VkFramebuffer framebuffer : new_framebuffers)
        {
            if (framebuffer != VK_NULL_HANDLE)
                vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
        new_framebuffers.clear();
        for (VkPipeline& ui_pipeline : new_ui_pipelines)
        {
            if (ui_pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, ui_pipeline, nullptr);
            ui_pipeline = VK_NULL_HANDLE;
        }
        if (new_surface_copy_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_surface_copy_pipeline, nullptr);
            new_surface_copy_pipeline = VK_NULL_HANDLE;
        }
        if (new_post_combine_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_post_combine_pipeline, nullptr);
            new_post_combine_pipeline = VK_NULL_HANDLE;
        }
        if (new_point_light_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_point_light_pipeline, nullptr);
            new_point_light_pipeline = VK_NULL_HANDLE;
        }
        if (new_reflected_light_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_reflected_light_pipeline, nullptr);
            new_reflected_light_pipeline = VK_NULL_HANDLE;
        }
        if (new_spot_light_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_spot_light_pipeline, nullptr);
            new_spot_light_pipeline = VK_NULL_HANDLE;
        }
        if (new_shadowed_spot_light_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_shadowed_spot_light_pipeline, nullptr);
            new_shadowed_spot_light_pipeline = VK_NULL_HANDLE;
        }
        if (new_light_mask_back_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_light_mask_back_pipeline, nullptr);
            new_light_mask_back_pipeline = VK_NULL_HANDLE;
        }
        if (new_light_mask_front_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_light_mask_front_pipeline, nullptr);
            new_light_mask_front_pipeline = VK_NULL_HANDLE;
        }
        if (new_sun_mask_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_sun_mask_pipeline, nullptr);
            new_sun_mask_pipeline = VK_NULL_HANDLE;
        }
        if (new_sun_light_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_sun_light_pipeline, nullptr);
            new_sun_light_pipeline = VK_NULL_HANDLE;
        }
        for (VkPipeline& pipeline : new_emissive_pipelines)
        {
            if (pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        if (!new_surface_copy_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_surface_copy_descriptor_sets.size()),
                new_surface_copy_descriptor_sets.data());
            new_surface_copy_descriptor_sets.clear();
        }
        if (!new_post_combine_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_post_combine_descriptor_sets.size()),
                new_post_combine_descriptor_sets.data());
            new_post_combine_descriptor_sets.clear();
        }
        if (!new_point_light_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_point_light_descriptor_sets.size()),
                new_point_light_descriptor_sets.data());
            new_point_light_descriptor_sets.clear();
        }
        if (!new_spot_light_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_spot_light_descriptor_sets.size()),
                new_spot_light_descriptor_sets.data());
            new_spot_light_descriptor_sets.clear();
        }
        if (!new_shadowed_spot_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_shadowed_spot_descriptor_sets.size()),
                new_shadowed_spot_descriptor_sets.data());
            new_shadowed_spot_descriptor_sets.clear();
        }
        if (!new_sun_mask_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_sun_mask_descriptor_sets.size()),
                new_sun_mask_descriptor_sets.data());
            new_sun_mask_descriptor_sets.clear();
        }
        if (!new_sun_light_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_sun_light_descriptor_sets.size()),
                new_sun_light_descriptor_sets.data());
            new_sun_light_descriptor_sets.clear();
        }
        if (!new_emissive_descriptor_sets.empty())
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    new_emissive_descriptor_sets.size()),
                new_emissive_descriptor_sets.data());
            new_emissive_descriptor_sets.clear();
        }
        if (new_surface_copy_vertex_buffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(
                device_, new_surface_copy_vertex_buffer, nullptr);
            new_surface_copy_vertex_buffer = VK_NULL_HANDLE;
        }
        if (new_surface_copy_vertex_memory != VK_NULL_HANDLE)
        {
            memory_allocator_.free(new_surface_copy_vertex_memory);
            new_surface_copy_vertex_memory = VK_NULL_HANDLE;
        }
        if (new_post_combine_vertex_buffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(
                device_, new_post_combine_vertex_buffer, nullptr);
            new_post_combine_vertex_buffer = VK_NULL_HANDLE;
        }
        if (new_post_combine_vertex_memory != VK_NULL_HANDLE)
        {
            memory_allocator_.free(new_post_combine_vertex_memory);
            new_post_combine_vertex_memory = VK_NULL_HANDLE;
        }
        if (new_sun_volume_vertex_buffer != VK_NULL_HANDLE)
        {
            vkDestroyBuffer(
                device_, new_sun_volume_vertex_buffer, nullptr);
            new_sun_volume_vertex_buffer = VK_NULL_HANDLE;
        }
        if (new_sun_volume_vertex_memory != VK_NULL_HANDLE)
        {
            memory_allocator_.free(new_sun_volume_vertex_memory);
            new_sun_volume_vertex_memory = VK_NULL_HANDLE;
        }
        if (new_sampled_opaque_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_sampled_opaque_pipeline, nullptr);
            new_sampled_opaque_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_static_lmh_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_static_lmh_flat_pipeline, nullptr);
            new_deferred_static_lmh_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_static_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_static_flat_pipeline, nullptr);
            new_deferred_static_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_static_lmh_aref_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_static_lmh_aref_flat_pipeline, nullptr);
            new_deferred_static_lmh_aref_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_static_aref_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_static_aref_flat_pipeline, nullptr);
            new_deferred_static_aref_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_static_terrain_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_static_terrain_flat_pipeline, nullptr);
            new_deferred_static_terrain_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_model_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_model_flat_pipeline, nullptr);
            new_deferred_model_flat_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_model_aref_flat_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(
                device_, new_deferred_model_aref_flat_pipeline, nullptr);
            new_deferred_model_aref_flat_pipeline = VK_NULL_HANDLE;
        }
        for (VkPipeline* tree_pipeline : {
                 &new_deferred_tree_wind_flat_pipeline,
                 &new_deferred_tree_static_flat_pipeline,
                 &new_deferred_tree_wind_blend_flat_pipeline,
                 &new_deferred_tree_static_blend_flat_pipeline})
        {
            if (*tree_pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, *tree_pipeline, nullptr);
            *tree_pipeline = VK_NULL_HANDLE;
        }
        if (new_deferred_lod_pipeline != VK_NULL_HANDLE)
        {
            vkDestroyPipeline(device_, new_deferred_lod_pipeline, nullptr);
            new_deferred_lod_pipeline = VK_NULL_HANDLE;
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
        for (VkImageView view : new_scene_color_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_scene_color_views.clear();
        for (VkImage image : new_scene_color_images)
        {
            if (image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image, nullptr);
        }
        new_scene_color_images.clear();
        for (R5VulkanAllocation memory : new_scene_color_memories)
        {
            if (memory != VK_NULL_HANDLE)
                memory_allocator_.free(memory);
        }
        new_scene_color_memories.clear();
        for (VkImageView view : new_gbuffer_position_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_gbuffer_position_views.clear();
        for (VkImage image : new_gbuffer_position_images)
        {
            if (image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image, nullptr);
        }
        new_gbuffer_position_images.clear();
        for (R5VulkanAllocation memory : new_gbuffer_position_memories)
        {
            if (memory != VK_NULL_HANDLE)
                memory_allocator_.free(memory);
        }
        new_gbuffer_position_memories.clear();
        for (VkImageView view : new_gbuffer_albedo_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_gbuffer_albedo_views.clear();
        for (VkImage image : new_gbuffer_albedo_images)
        {
            if (image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image, nullptr);
        }
        new_gbuffer_albedo_images.clear();
        for (R5VulkanAllocation memory : new_gbuffer_albedo_memories)
        {
            if (memory != VK_NULL_HANDLE)
                memory_allocator_.free(memory);
        }
        new_gbuffer_albedo_memories.clear();
        for (VkImageView view : new_light_accumulator_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_light_accumulator_views.clear();
        for (VkImage image : new_light_accumulator_images)
        {
            if (image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image, nullptr);
        }
        new_light_accumulator_images.clear();
        for (R5VulkanAllocation memory : new_light_accumulator_memories)
        {
            if (memory != VK_NULL_HANDLE)
                memory_allocator_.free(memory);
        }
        new_light_accumulator_memories.clear();
        for (VkImageView view : new_depth_views)
        {
            if (view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, view, nullptr);
        }
        new_depth_views.clear();
        for (VkImage image : new_depth_images)
        {
            if (image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image, nullptr);
        }
        new_depth_images.clear();
        for (R5VulkanAllocation memory : new_depth_memories)
        {
            if (memory != VK_NULL_HANDLE)
                memory_allocator_.free(memory);
        }
        new_depth_memories.clear();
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
        new_scene_color_images.resize(new_images.size(), VK_NULL_HANDLE);
        new_scene_color_memories.resize(new_images.size(), VK_NULL_HANDLE);
        new_scene_color_views.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_position_images.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_position_memories.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_position_views.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_albedo_images.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_albedo_memories.resize(new_images.size(), VK_NULL_HANDLE);
        new_gbuffer_albedo_views.resize(new_images.size(), VK_NULL_HANDLE);
        new_light_accumulator_images.resize(
            new_images.size(), VK_NULL_HANDLE);
        new_light_accumulator_memories.resize(
            new_images.size(), VK_NULL_HANDLE);
        new_light_accumulator_views.resize(
            new_images.size(), VK_NULL_HANDLE);
        new_depth_images.resize(new_images.size(), VK_NULL_HANDLE);
        new_depth_memories.resize(new_images.size(), VK_NULL_HANDLE);
        new_depth_views.resize(new_images.size(), VK_NULL_HANDLE);
        new_framebuffers.resize(new_images.size(), VK_NULL_HANDLE);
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

          const auto create_gbuffer_attachment =
              [&](VkFormat attachment_format, VkImage &image,
                  R5VulkanAllocation &memory, VkImageView &view,
                  const char *operation) noexcept {
                VkImageCreateInfo image_info = {
                    .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                    .imageType = VK_IMAGE_TYPE_2D,
                    .format = attachment_format,
                    .extent = {
                        .width = extent.width,
                               .height = extent.height,
                               .depth = 1},
                    .mipLevels = 1,
                    .arrayLayers = 1,
                    .samples = VK_SAMPLE_COUNT_1_BIT,
                    .tiling = VK_IMAGE_TILING_OPTIMAL,
                    .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                             VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                             VK_IMAGE_USAGE_SAMPLED_BIT,
                    .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                    .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                };
                if (!check(vkCreateImage(device_, &image_info, nullptr, &image), operation))
                  return false;
                if (!check(memory_allocator_.allocate_for_image(image,
                        R5VulkanMemoryUsage::Device, operation, memory), operation))
                {
                  return false;
                }
                VkImageViewCreateInfo attachment_view_info = {
                    .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                    .image = image,
                    .viewType = VK_IMAGE_VIEW_TYPE_2D,
                    .format = attachment_format,
                    .components = {
                        .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                                   .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                                   .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                                   .a = VK_COMPONENT_SWIZZLE_IDENTITY},
                    .subresourceRange = {.aspectMask =
                                             VK_IMAGE_ASPECT_COLOR_BIT,
                                         .levelCount = 1,
                                         .layerCount = 1},
                };
                return check(vkCreateImageView(device_, &attachment_view_info, nullptr, &view), operation);
              };
          if (!create_gbuffer_attachment(
                  scene_color_format, new_scene_color_images[index],
                  new_scene_color_memories[index],
                  new_scene_color_views[index],
                  "create R4 composed-scene attachment")) {
            clean_new_swapchain();
            return Status::Fatal;
          }
          if (!create_gbuffer_attachment(
                  gbuffer_position_format, new_gbuffer_position_images[index],
                  new_gbuffer_position_memories[index],
                  new_gbuffer_position_views[index],
                  "create G-buffer position attachment")) {
            clean_new_swapchain();
            return Status::Fatal;
          }
          if (!create_gbuffer_attachment(
                  gbuffer_albedo_format, new_gbuffer_albedo_images[index],
                  new_gbuffer_albedo_memories[index],
                  new_gbuffer_albedo_views[index],
                  "create R4 G-buffer albedo/gloss attachment")) {
            clean_new_swapchain();
            return Status::Fatal;
          }
          if (!create_gbuffer_attachment(light_accumulator_format,
                  new_light_accumulator_images[index],
                  new_light_accumulator_memories[index],
                  new_light_accumulator_views[index],
                  "create R4 FP16 light accumulator attachment"))
          {
            clean_new_swapchain();
            return Status::Fatal;
          }

          VkImageCreateInfo image_info = {
              .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
              .imageType = VK_IMAGE_TYPE_2D,
              .format = depth_format,
              .extent = {
                  .width = extent.width,
                         .height = extent.height,
                         .depth = 1},
              .mipLevels = 1,
              .arrayLayers = 1,
              .samples = VK_SAMPLE_COUNT_1_BIT,
              .tiling = VK_IMAGE_TILING_OPTIMAL,
              .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
              .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
              .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
          };
          if (!check(vkCreateImage(device_, &image_info, nullptr,
                                   &new_depth_images[index]),
                     "vkCreateImage(depth)")) {
            clean_new_swapchain();
            return Status::Fatal;
          }
            if (!check(memory_allocator_.allocate_for_image(new_depth_images[index],
                    R5VulkanMemoryUsage::Device, "depth",
                    new_depth_memories[index]), "VMA allocate(depth)"))
            {
                clean_new_swapchain();
                return Status::Fatal;
            }
            view_info.image = new_depth_images[index];
            view_info.format = depth_format;
            view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
            if (depth_format == VK_FORMAT_D24_UNORM_S8_UINT)
                view_info.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
            if (!check(vkCreateImageView(device_, &view_info, nullptr, &new_depth_views[index]),
                    "vkCreateImageView(depth)"))
            {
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

        VkShaderModule deferred_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule deferred_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("deffer_base_lmh_flat",
                R5ShaderStage::Vertex,
                CanonicalDeferredStaticLmhFlatVertexSpirv,
                sizeof(CanonicalDeferredStaticLmhFlatVertexSpirv),
                "vkCreateShaderModule(canonical deferred static LMH flat vertex)",
                deferred_vertex_shader))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        if (!create_shader_module("deffer_base_lmh_flat",
                R5ShaderStage::Fragment,
                CanonicalDeferredStaticLmhFlatFragmentSpirv,
                sizeof(CanonicalDeferredStaticLmhFlatFragmentSpirv),
                "vkCreateShaderModule(canonical deferred static LMH flat fragment)",
                deferred_fragment_shader))
        {
            vkDestroyShaderModule(device_, deferred_vertex_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = deferred_vertex_shader;
        shader_stages[1].module = deferred_fragment_shader;
        const VertexLayout deferred_layout = vertex_deferred_static_lmh_layout();
        const VkVertexInputBindingDescription deferred_binding = {
            .binding = 0,
            .stride = deferred_layout.stride,
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, VertexLayout::MaxAttributes> deferred_attributes = {};
        for (std::uint32_t index = 0; index < deferred_layout.attribute_count; ++index)
        {
          deferred_attributes[index] = {
              .location = index,
              .binding = 0,
              .format = vertex_format(deferred_layout.attributes[index].format),
              .offset = deferred_layout.attributes[index].offset};
        }
        vertex_input.pVertexBindingDescriptions = &deferred_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(deferred_layout.attribute_count);
        vertex_input.pVertexAttributeDescriptions = deferred_attributes.data();
        const std::array<VkPipelineColorBlendAttachmentState, 2> deferred_blend_attachments = {{
            blend_attachment, blend_attachment,
        }};
        blend.attachmentCount = static_cast<std::uint32_t>(deferred_blend_attachments.size());
        blend.pAttachments = deferred_blend_attachments.data();
        const VkStencilOpState geometry_coverage = {
            .failOp = VK_STENCIL_OP_KEEP,
            .passOp = VK_STENCIL_OP_REPLACE,
            .depthFailOp = VK_STENCIL_OP_KEEP,
            .compareOp = VK_COMPARE_OP_ALWAYS,
            .compareMask = surface_contract.geometry_stencil_compare_mask,
            .writeMask = surface_contract.geometry_stencil_write_mask,
            .reference = surface_contract.geometry_stencil_reference,
        };
        depth_stencil.stencilTestEnable = VK_TRUE;
        depth_stencil.front = geometry_coverage;
        depth_stencil.back = geometry_coverage;
        pipeline_info.layout = deferred_static_pipeline_layout_;
        pipeline_info.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1, &pipeline_info, nullptr,
            &new_deferred_static_lmh_flat_pipeline);
        vkDestroyShaderModule(device_, deferred_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, deferred_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(canonical deferred static LMH flat)");
            return Status::Fatal;
        }

        VkShaderModule flat_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule flat_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("deffer_base_flat",
                R5ShaderStage::Vertex,
                CanonicalDeferredStaticFlatVertexSpirv,
                sizeof(CanonicalDeferredStaticFlatVertexSpirv),
                "vkCreateShaderModule(canonical deferred static flat vertex)",
                flat_vertex_shader))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        if (!create_shader_module("deffer_base_flat",
                R5ShaderStage::Fragment,
                CanonicalDeferredStaticFlatFragmentSpirv,
                sizeof(CanonicalDeferredStaticFlatFragmentSpirv),
                "vkCreateShaderModule(canonical deferred static flat fragment)",
                flat_fragment_shader))
        {
            vkDestroyShaderModule(device_, flat_vertex_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = flat_vertex_shader;
        shader_stages[1].module = flat_fragment_shader;
        const VertexLayout flat_layout = vertex_deferred_static_layout();
        const VkVertexInputBindingDescription flat_binding = {
            .binding = 0,
            .stride = flat_layout.stride,
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
        std::array<VkVertexInputAttributeDescription, VertexLayout::MaxAttributes>
            flat_attributes = {};
        for (std::uint32_t index = 0; index < flat_layout.attribute_count; ++index)
        {
          flat_attributes[index] = {
              .location = index,
              .binding = 0,
              .format = vertex_format(flat_layout.attributes[index].format),
              .offset = flat_layout.attributes[index].offset};
        }
        vertex_input.pVertexBindingDescriptions = &flat_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(flat_layout.attribute_count);
        vertex_input.pVertexAttributeDescriptions = flat_attributes.data();
        blend.attachmentCount =
            static_cast<std::uint32_t>(deferred_blend_attachments.size());
        blend.pAttachments = deferred_blend_attachments.data();
        pipeline_info.layout = deferred_static_pipeline_layout_;
        pipeline_info.subpass = 0;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1, &pipeline_info,
            nullptr, &new_deferred_static_flat_pipeline);
        vkDestroyShaderModule(device_, flat_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, flat_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(canonical deferred static flat)");
            return Status::Fatal;
        }

        const auto create_r4_deferred_pipeline =
            [&](std::string_view vertex_name, std::string_view fragment_name,
                const VertexLayout& layout, VkPipeline& destination,
                const char* operation) noexcept -> bool
        {
            VkShaderModule recipe_vertex = VK_NULL_HANDLE;
            VkShaderModule recipe_fragment = VK_NULL_HANDLE;
            if (!create_shader_module(vertex_name, R5ShaderStage::Vertex,
                    nullptr, 0, operation, recipe_vertex))
                return false;
            if (!create_shader_module(fragment_name, R5ShaderStage::Fragment,
                    nullptr, 0, operation, recipe_fragment))
            {
                vkDestroyShaderModule(device_, recipe_vertex, nullptr);
                return false;
            }

            shader_stages[0].module = recipe_vertex;
            shader_stages[1].module = recipe_fragment;
            const VkVertexInputBindingDescription recipe_binding = {
                .binding = 0,
                .stride = layout.stride,
                .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
            std::array<VkVertexInputAttributeDescription,
                VertexLayout::MaxAttributes> recipe_attributes = {};
            for (std::uint32_t index = 0;
                 index < layout.attribute_count; ++index)
            {
                recipe_attributes[index] = {
                    .location = index,
                    .binding = 0,
                    .format = vertex_format(layout.attributes[index].format),
                    .offset = layout.attributes[index].offset};
            }
            vertex_input.pVertexBindingDescriptions = &recipe_binding;
            vertex_input.vertexAttributeDescriptionCount =
                static_cast<std::uint32_t>(layout.attribute_count);
            vertex_input.pVertexAttributeDescriptions =
                recipe_attributes.data();
            std::array<VkPipelineColorBlendAttachmentState, 2>
                recipe_blend_attachments = deferred_blend_attachments;
            blend.attachmentCount = static_cast<std::uint32_t>(
                recipe_blend_attachments.size());
            blend.pAttachments = recipe_blend_attachments.data();
            pipeline_info.layout = deferred_static_pipeline_layout_;
            pipeline_info.subpass = 0;
            const VkResult recipe_result = vkCreateGraphicsPipelines(device_,
                pipeline_cache_, 1, &pipeline_info, nullptr, &destination);
            vkDestroyShaderModule(device_, recipe_fragment, nullptr);
            vkDestroyShaderModule(device_, recipe_vertex, nullptr);
            return recipe_result == VK_SUCCESS ||
                check(recipe_result, operation);
        };

        const auto create_r4_tree_pipeline =
            [&](R4MaterialRecipe recipe, VkPipeline& destination,
                const char* operation) noexcept -> bool
        {
            detail::R4TreePipelineContract contract;
            if (!detail::r4_tree_pipeline_contract(recipe, contract) ||
                contract.color_blend)
            {
                return false;
            }
            const std::string_view vertex_name =
                contract.vertex == detail::R4TreeVertexFamily::Wind ?
                    "deffer_tree_flat" : "deffer_tree_s_flat";
            const std::string_view fragment_name =
                contract.fragment == detail::R4TreeFragmentFamily::AlphaTest ?
                    "deffer_base_aref_flat" : "deffer_base_flat";
            return create_r4_deferred_pipeline(vertex_name, fragment_name,
                vertex_tree_layout(), destination, operation);
        };

        if (!create_r4_deferred_pipeline("deffer_base_lmh_flat",
                "deffer_base_lmh_aref_flat", deferred_layout,
                new_deferred_static_lmh_aref_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 LMH alpha-test recipe)") ||
            !create_r4_deferred_pipeline("deffer_base_flat",
                "deffer_base_aref_flat", flat_layout,
                new_deferred_static_aref_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 alpha-test recipe)") ||
            !create_r4_deferred_pipeline("deffer_impl_flat_d",
                "deffer_impl_flat_d", flat_layout,
                new_deferred_static_terrain_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 B_BmmD terrain recipe)") ||
            !create_r4_deferred_pipeline("deffer_model_flat",
                "deffer_base_flat", vertex_deferred_model_layout(),
                new_deferred_model_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 deferred model recipe)") ||
            !create_r4_deferred_pipeline("deffer_model_flat",
                "deffer_base_aref_flat", vertex_deferred_model_layout(),
                new_deferred_model_aref_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 alpha-test deferred model recipe)") ||
            !create_r4_tree_pipeline(R4MaterialRecipe::TreeWind,
                new_deferred_tree_wind_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 wind tree recipe)") ||
            !create_r4_tree_pipeline(R4MaterialRecipe::TreeStatic,
                new_deferred_tree_static_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 static tree recipe)") ||
            !create_r4_tree_pipeline(R4MaterialRecipe::TreeWindBlend,
                new_deferred_tree_wind_blend_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 alpha-test wind tree recipe)") ||
            !create_r4_tree_pipeline(R4MaterialRecipe::TreeStaticBlend,
                new_deferred_tree_static_blend_flat_pipeline,
                "vkCreateGraphicsPipelines(R4 alpha-test static tree recipe)") ||
            !create_r4_deferred_pipeline("lod", "lod",
                vertex_lod_layout(), new_deferred_lod_pipeline,
                "vkCreateGraphicsPipelines(R4 LOD impostor recipe)"))
        {
            clean_new_swapchain();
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
                                              .format =
                                                  VK_FORMAT_R8G8B8A8_UNORM,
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
        pipeline_info.pNext = nullptr;
        pipeline_info.renderPass = new_render_pass;

        VkShaderModule surface_copy_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule surface_copy_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("combine_1",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 combine vertex)",
                surface_copy_vertex_shader) ||
            !create_shader_module("combine_1_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 combine fragment)",
                surface_copy_fragment_shader))
        {
            if (surface_copy_vertex_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, surface_copy_vertex_shader, nullptr);
            if (surface_copy_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, surface_copy_fragment_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = surface_copy_vertex_shader;
        shader_stages[1].module = surface_copy_fragment_shader;
        const std::array<VkVertexInputAttributeDescription, 2>
            combine_attributes = {{
                {.location = 0,
                 .binding = 0,
                 .format = VK_FORMAT_R32G32B32A32_SFLOAT,
                 .offset = 0},
                {.location = 1,
                 .binding = 0,
                 .format = VK_FORMAT_R32G32_SFLOAT,
                 .offset = 20},
            }};
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(combine_attributes.size());
        vertex_input.pVertexAttributeDescriptions =
            combine_attributes.data();
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        blend_attachment.blendEnable = VK_FALSE;
        pipeline_info.layout = surface_copy_pipeline_layout_;
        pipeline_info.pDynamicState = &dynamic;
        pipeline_info.subpass = 2;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline_info, nullptr, &new_surface_copy_pipeline);
        vkDestroyShaderModule(
            device_, surface_copy_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, surface_copy_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(R4 combine)");
            return Status::Fatal;
        }

        VkShaderModule light_volume_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule point_light_fragment_shader = VK_NULL_HANDLE;
        VkShaderModule reflected_light_fragment_shader = VK_NULL_HANDLE;
        VkShaderModule spot_light_fragment_shader = VK_NULL_HANDLE;
        VkShaderModule shadowed_spot_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule shadowed_spot_fragment_shader = VK_NULL_HANDLE;
        VkShaderModule light_mask_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule light_mask_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("accum_volume",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 light volume vertex)",
                light_volume_vertex_shader) ||
            !create_shader_module("accum_omni_unshadowed_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 point light fragment)",
                point_light_fragment_shader) ||
            !create_shader_module("accum_indirect_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 reflected light fragment)",
                reflected_light_fragment_shader) ||
            !create_shader_module("accum_spot_unshadowed_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 spot light fragment)",
                spot_light_fragment_shader) ||
            !create_shader_module("accum_volume",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 shadowed spot vertex)",
                shadowed_spot_vertex_shader,
                "local.spot.normal.nomsaa") ||
            !create_shader_module("accum_spot_normal_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 shadowed spot fragment)",
                shadowed_spot_fragment_shader,
                "local.spot.normal.nomsaa") ||
            !create_shader_module("accum_mask",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 light mask vertex)",
                light_mask_vertex_shader) ||
            !create_shader_module("dumb",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 light mask fragment)",
                light_mask_fragment_shader))
        {
            if (light_volume_vertex_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, light_volume_vertex_shader, nullptr);
            if (point_light_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, point_light_fragment_shader, nullptr);
            if (reflected_light_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, reflected_light_fragment_shader, nullptr);
            if (spot_light_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, spot_light_fragment_shader, nullptr);
            if (shadowed_spot_vertex_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, shadowed_spot_vertex_shader, nullptr);
            if (shadowed_spot_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, shadowed_spot_fragment_shader, nullptr);
            if (light_mask_vertex_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, light_mask_vertex_shader, nullptr);
            if (light_mask_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, light_mask_fragment_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = light_volume_vertex_shader;
        shader_stages[1].module = point_light_fragment_shader;
        const VkVertexInputBindingDescription light_volume_binding = {
            .binding = 0,
            .stride = sizeof(VertexPositionColor),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        };
        const VkVertexInputAttributeDescription light_volume_attribute = {
            .location = 0,
            .binding = 0,
            .format = VK_FORMAT_R32G32B32_SFLOAT,
            .offset = 0,
        };
        vertex_input.pVertexBindingDescriptions = &light_volume_binding;
        vertex_input.vertexAttributeDescriptionCount = 1;
        vertex_input.pVertexAttributeDescriptions =
            &light_volume_attribute;
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        rasterization.cullMode = VK_CULL_MODE_FRONT_BIT;
        rasterization.frontFace = VK_FRONT_FACE_CLOCKWISE;
        depth_stencil.depthTestEnable = VK_FALSE;
        depth_stencil.depthWriteEnable = VK_FALSE;
        const VkStencilOpState light_accumulation_stencil = {
            .failOp = VK_STENCIL_OP_KEEP,
            .passOp = VK_STENCIL_OP_KEEP,
            .depthFailOp = VK_STENCIL_OP_KEEP,
            .compareOp = VK_COMPARE_OP_EQUAL,
            .compareMask = 0xff,
            .writeMask = 0x00,
            .reference = LocalLightStencilMarker,
        };
        depth_stencil.stencilTestEnable = VK_TRUE;
        depth_stencil.front = light_accumulation_stencil;
        depth_stencil.back = light_accumulation_stencil;
        blend_attachment.blendEnable = VK_TRUE;
        blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
        blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        pipeline_info.layout = point_light_pipeline_layout_;
        pipeline_info.pDynamicState = &dynamic;
        pipeline_info.subpass = 1;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline_info, nullptr, &new_point_light_pipeline);
        if (result == VK_SUCCESS)
        {
            shader_stages[1].module = reflected_light_fragment_shader;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr, &new_reflected_light_pipeline);
        }
        if (result == VK_SUCCESS)
        {
            shader_stages[1].module = spot_light_fragment_shader;
            pipeline_info.layout = spot_light_pipeline_layout_;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr, &new_spot_light_pipeline);
        }
        if (result == VK_SUCCESS)
        {
            shader_stages[0].module = shadowed_spot_vertex_shader;
            shader_stages[1].module = shadowed_spot_fragment_shader;
            pipeline_info.layout = shadowed_spot_pipeline_layout_;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr,
                &new_shadowed_spot_light_pipeline);
        }
        if (result == VK_SUCCESS)
        {
            shader_stages[0].module = light_mask_vertex_shader;
            shader_stages[1].module = light_mask_fragment_shader;
            pipeline_info.layout = point_light_pipeline_layout_;
            blend_attachment.blendEnable = VK_FALSE;
            blend_attachment.colorWriteMask = 0;
            depth_stencil.depthTestEnable = VK_TRUE;
            depth_stencil.depthWriteEnable = VK_FALSE;
            depth_stencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
            const VkStencilOpState mask_back_stencil = {
                .failOp = VK_STENCIL_OP_KEEP,
                .passOp = VK_STENCIL_OP_KEEP,
                .depthFailOp = VK_STENCIL_OP_REPLACE,
                .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
                .compareMask = 0x01,
                .writeMask = 0xff,
                .reference = LocalLightStencilMarker,
            };
            depth_stencil.front = mask_back_stencil;
            depth_stencil.back = mask_back_stencil;
            rasterization.cullMode = VK_CULL_MODE_FRONT_BIT;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr, &new_light_mask_back_pipeline);
        }
        if (result == VK_SUCCESS)
        {
            const VkStencilOpState mask_front_stencil = {
                .failOp = VK_STENCIL_OP_KEEP,
                .passOp = VK_STENCIL_OP_KEEP,
                .depthFailOp = VK_STENCIL_OP_REPLACE,
                .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
                .compareMask = 0xff,
                .writeMask = 0xff,
                .reference = 0x01,
            };
            depth_stencil.front = mask_front_stencil;
            depth_stencil.back = mask_front_stencil;
            rasterization.cullMode = VK_CULL_MODE_BACK_BIT;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr, &new_light_mask_front_pipeline);
        }
        vkDestroyShaderModule(
            device_, light_mask_fragment_shader, nullptr);
        vkDestroyShaderModule(
            device_, light_mask_vertex_shader, nullptr);
        vkDestroyShaderModule(
            device_, spot_light_fragment_shader, nullptr);
        vkDestroyShaderModule(
            device_, shadowed_spot_fragment_shader, nullptr);
        vkDestroyShaderModule(
            device_, shadowed_spot_vertex_shader, nullptr);
        vkDestroyShaderModule(
            device_, reflected_light_fragment_shader, nullptr);
        vkDestroyShaderModule(
            device_, point_light_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, light_volume_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(R4 local light)");
            return Status::Fatal;
        }
        VkShaderModule sun_mask_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule sun_mask_fragment_shader = VK_NULL_HANDLE;
        VkShaderModule sun_light_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule sun_light_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("stub_notransform_t",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 sun mask vertex)",
                sun_mask_vertex_shader) ||
            !create_shader_module("accum_sun_mask_nomsaa",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 sun mask fragment)",
                sun_mask_fragment_shader) ||
            !create_shader_module("accum_sun",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 sun light vertex)",
                sun_light_vertex_shader) ||
            !create_shader_module("accum_sun_near_nomsaa_nominmax",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 sun light fragment)",
                sun_light_fragment_shader))
        {
            for (VkShaderModule module : {sun_mask_vertex_shader,
                     sun_mask_fragment_shader, sun_light_vertex_shader,
                     sun_light_fragment_shader})
            {
                if (module != VK_NULL_HANDLE)
                    vkDestroyShaderModule(device_, module, nullptr);
            }
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = sun_mask_vertex_shader;
        shader_stages[1].module = sun_mask_fragment_shader;
        const VkVertexInputBindingDescription sun_binding = {
            .binding = 0,
            .stride = sizeof(VertexTL),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        };
        const std::array<VkVertexInputAttributeDescription, 3>
            sun_attributes = {{
                {.location = 0,
                 .binding = 0,
                 .format = VK_FORMAT_R32G32B32A32_SFLOAT,
                 .offset = 0},
                {.location = 1,
                 .binding = 0,
                 .format = VK_FORMAT_R32G32_SFLOAT,
                 .offset = 20},
                {.location = 2,
                 .binding = 0,
                 .format = VK_FORMAT_R8G8B8A8_UNORM,
                 .offset = 16},
            }};
        vertex_input.pVertexBindingDescriptions = &sun_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(sun_attributes.size());
        vertex_input.pVertexAttributeDescriptions =
            sun_attributes.data();
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        depth_stencil.depthTestEnable = VK_FALSE;
        depth_stencil.depthWriteEnable = VK_FALSE;
        const VkStencilOpState sun_mask_stencil = {
            .failOp = VK_STENCIL_OP_KEEP,
            .passOp = VK_STENCIL_OP_REPLACE,
            .depthFailOp = VK_STENCIL_OP_KEEP,
            .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL,
            .compareMask = 0x01,
            .writeMask = 0xff,
            .reference = LocalLightStencilMarker,
        };
        depth_stencil.stencilTestEnable = VK_TRUE;
        depth_stencil.front = sun_mask_stencil;
        depth_stencil.back = sun_mask_stencil;
        blend_attachment.blendEnable = VK_FALSE;
        blend_attachment.colorWriteMask = 0;
        pipeline_info.layout = sun_mask_pipeline_layout_;
        pipeline_info.subpass = 1;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline_info, nullptr, &new_sun_mask_pipeline);
        if (result == VK_SUCCESS)
        {
            shader_stages[0].module = sun_light_vertex_shader;
            shader_stages[1].module = sun_light_fragment_shader;
            vertex_input.vertexAttributeDescriptionCount = 1;
            const VkStencilOpState sun_light_stencil = {
                .failOp = VK_STENCIL_OP_KEEP,
                .passOp = VK_STENCIL_OP_KEEP,
                .depthFailOp = VK_STENCIL_OP_KEEP,
                .compareOp = VK_COMPARE_OP_EQUAL,
                .compareMask = 0xff,
                .writeMask = 0x00,
                .reference = LocalLightStencilMarker,
            };
            depth_stencil.front = sun_light_stencil;
            depth_stencil.back = sun_light_stencil;
            blend_attachment.blendEnable = VK_TRUE;
            blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
            blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
            blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
            blend_attachment.colorWriteMask =
                VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            pipeline_info.layout = sun_light_pipeline_layout_;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr, &new_sun_light_pipeline);
        }
        for (VkShaderModule module : {sun_mask_vertex_shader,
                 sun_mask_fragment_shader, sun_light_vertex_shader,
                 sun_light_fragment_shader})
        {
            vkDestroyShaderModule(device_, module, nullptr);
        }
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(R4 sun light)");
            return Status::Fatal;
        }
        VkShaderModule emissive_vertex_shader = VK_NULL_HANDLE;
        if (!create_shader_module("shadow_direct_model",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 emissive model vertex)",
                emissive_vertex_shader))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VertexLayout emissive_layout =
            vertex_deferred_model_layout();
        const VkVertexInputBindingDescription emissive_binding = {
            .binding = 0,
            .stride = emissive_layout.stride,
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        };
        std::array<VkVertexInputAttributeDescription,
            VertexLayout::MaxAttributes> emissive_attributes = {};
        for (std::uint32_t index = 0;
             index < emissive_layout.attribute_count; ++index)
        {
            emissive_attributes[index] = {
                .location = index,
                .binding = 0,
                .format = vertex_format(
                    emissive_layout.attributes[index].format),
                .offset = emissive_layout.attributes[index].offset,
            };
        }
        vertex_input.pVertexBindingDescriptions = &emissive_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(
                emissive_layout.attribute_count);
        vertex_input.pVertexAttributeDescriptions =
            emissive_attributes.data();
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        rasterization.cullMode = VK_CULL_MODE_BACK_BIT;
        rasterization.frontFace = VK_FRONT_FACE_CLOCKWISE;
        depth_stencil.depthTestEnable = VK_TRUE;
        depth_stencil.depthWriteEnable = VK_FALSE;
        depth_stencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        const VkStencilOpState emissive_stencil = {
            .failOp = VK_STENCIL_OP_KEEP,
            .passOp = VK_STENCIL_OP_REPLACE,
            .depthFailOp = VK_STENCIL_OP_KEEP,
            .compareOp = VK_COMPARE_OP_ALWAYS,
            .compareMask = 0xff,
            .writeMask = 0xff,
            .reference = 0x01,
        };
        depth_stencil.stencilTestEnable = VK_TRUE;
        depth_stencil.front = emissive_stencil;
        depth_stencil.back = emissive_stencil;
        blend_attachment.blendEnable = VK_FALSE;
        blend_attachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        blend.attachmentCount = 1;
        blend.pAttachments = &blend_attachment;
        pipeline_info.layout = emissive_pipeline_layout_;
        pipeline_info.subpass = 1;
        shader_stages[0].module = emissive_vertex_shader;
        constexpr std::array<std::string_view, 3> emissive_fragments = {
            "accum_emissive", "accum_emissive_det", "accum_emissivel"};
        for (std::size_t index = 0;
             index < emissive_fragments.size(); ++index)
        {
            VkShaderModule fragment = VK_NULL_HANDLE;
            if (!create_shader_module(emissive_fragments[index],
                    R5ShaderStage::Fragment, nullptr, 0,
                    "vkCreateShaderModule(R4 emissive fragment)",
                    fragment))
            {
                result = VK_ERROR_INITIALIZATION_FAILED;
                break;
            }
            shader_stages[1].module = fragment;
            result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
                &pipeline_info, nullptr,
                &new_emissive_pipelines[index]);
            vkDestroyShaderModule(device_, fragment, nullptr);
            if (result != VK_SUCCESS)
                break;
        }
        vkDestroyShaderModule(device_, emissive_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result, "vkCreateGraphicsPipelines(R4 emissive)");
            return Status::Fatal;
        }

        struct PostCombineVertex
        {
            float position[4];
            float texcoord0[2];
            float texcoord1[2];
            float texcoord2[2];
            float texcoord3[2];
            float texcoord4[2];
            float texcoord5[4];
            float texcoord6[4];
        };
        static_assert(sizeof(PostCombineVertex) == 88,
            "R5 post-combine vertices must match R4 v_aa");

        VkShaderModule post_combine_vertex_shader = VK_NULL_HANDLE;
        VkShaderModule post_combine_fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module("stub_notransform_aa_AA",
                R5ShaderStage::Vertex, nullptr, 0,
                "vkCreateShaderModule(R4 combine_2_NAA vertex)",
                post_combine_vertex_shader) ||
            !create_shader_module("combine_2_NAA",
                R5ShaderStage::Fragment, nullptr, 0,
                "vkCreateShaderModule(R4 combine_2_NAA fragment)",
                post_combine_fragment_shader))
        {
            if (post_combine_vertex_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, post_combine_vertex_shader, nullptr);
            if (post_combine_fragment_shader != VK_NULL_HANDLE)
                vkDestroyShaderModule(
                    device_, post_combine_fragment_shader, nullptr);
            clean_new_swapchain();
            return Status::Fatal;
        }
        shader_stages[0].module = post_combine_vertex_shader;
        shader_stages[1].module = post_combine_fragment_shader;
        const VkVertexInputBindingDescription post_combine_binding = {
            .binding = 0,
            .stride = sizeof(PostCombineVertex),
            .inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
        };
        const std::array<VkVertexInputAttributeDescription, 8>
            post_combine_attributes = {{
                {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                    offsetof(PostCombineVertex, position)},
                {1, 0, VK_FORMAT_R32G32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord0)},
                {2, 0, VK_FORMAT_R32G32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord1)},
                {3, 0, VK_FORMAT_R32G32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord2)},
                {4, 0, VK_FORMAT_R32G32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord3)},
                {5, 0, VK_FORMAT_R32G32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord4)},
                {6, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord5)},
                {7, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
                    offsetof(PostCombineVertex, texcoord6)},
            }};
        vertex_input.pVertexBindingDescriptions = &post_combine_binding;
        vertex_input.vertexAttributeDescriptionCount =
            static_cast<std::uint32_t>(post_combine_attributes.size());
        vertex_input.pVertexAttributeDescriptions =
            post_combine_attributes.data();
        input_assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        rasterization.cullMode = VK_CULL_MODE_NONE;
        depth_stencil.depthTestEnable = VK_FALSE;
        depth_stencil.depthWriteEnable = VK_FALSE;
        depth_stencil.stencilTestEnable = VK_FALSE;
        blend_attachment.blendEnable = VK_FALSE;
        blend_attachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineRenderingCreateInfo post_combine_rendering = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
            .colorAttachmentCount = 1,
            .pColorAttachmentFormats = &format.format,
        };
        pipeline_info.pNext = &post_combine_rendering;
        pipeline_info.layout = post_combine_pipeline_layout_;
        pipeline_info.renderPass = VK_NULL_HANDLE;
        pipeline_info.subpass = 0;
        pipeline_info.pDynamicState = &dynamic;
        result = vkCreateGraphicsPipelines(device_, pipeline_cache_, 1,
            &pipeline_info, nullptr, &new_post_combine_pipeline);
        vkDestroyShaderModule(
            device_, post_combine_fragment_shader, nullptr);
        vkDestroyShaderModule(device_, post_combine_vertex_shader, nullptr);
        if (result != VK_SUCCESS)
        {
            clean_new_swapchain();
            check(result,
                "vkCreateGraphicsPipelines(R4 combine_2_NAA)");
            return Status::Fatal;
        }

        constexpr float jitter_extent = 64.f;
        const float jitter_scale_x =
            static_cast<float>(extent.width) / jitter_extent;
        const float jitter_scale_y =
            static_cast<float>(extent.height) / jitter_extent;
        const std::array<VertexTL, 4> surface_copy_vertices = {{
            {{-1.f, -1.f, 0.f, 1.f}, 0xffffffffu,
             {0.f, jitter_scale_y}},
            {{-1.f, 1.f, 0.f, 0.f}, 0xffffffffu, {0.f, 0.f}},
            {{1.f, -1.f, 1.f, 1.f}, 0xffffffffu,
             {jitter_scale_x, jitter_scale_y}},
            {{1.f, 1.f, 1.f, 0.f}, 0xffffffffu,
             {jitter_scale_x, 0.f}},
        }};
        if (!create_uploaded_buffer(surface_copy_vertices.data(),
                sizeof(surface_copy_vertices),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                "R4 combine quad", new_surface_copy_vertex_buffer,
                new_surface_copy_vertex_memory))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        const float width = static_cast<float>(extent.width);
        const float height = static_cast<float>(extent.height);
        const float ddw = 1.f / width;
        const float ddh = 1.f / height;
        const float u0 = .5f / width;
        const float v0 = .5f / height;
        const float u1 = (width + .5f) / width;
        const float v1 = (height + .5f) / height;
        const auto make_post_combine_vertex =
            [&](float x, float y, float u, float v) {
                return PostCombineVertex{
                    {x, y, 0.f, 1.f},
                    {u, v},
                    {u - ddw, v - ddh},
                    {u + ddw, v + ddh},
                    {u + ddw, v - ddh},
                    {u - ddw, v + ddh},
                    {u - ddw, v, v, u + ddw},
                    {u, v - ddh, v + ddh, u},
                };
        };
        const std::array<PostCombineVertex, 4> post_combine_vertices = {{
            make_post_combine_vertex(-.5f, -.5f, u0, v1),
            make_post_combine_vertex(-.5f, height - .5f, u0, v0),
            make_post_combine_vertex(width - .5f, -.5f, u1, v1),
            make_post_combine_vertex(width - .5f, height - .5f, u1, v0),
        }};
        if (!create_uploaded_buffer(post_combine_vertices.data(),
                sizeof(post_combine_vertices),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                "R4 combine_2_NAA quad",
                new_post_combine_vertex_buffer,
                new_post_combine_vertex_memory))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }
        const std::array<VertexTL, 4> sun_volume_vertices = {{
            {{-1.f, -1.f, 0.00001f, 1.f}, 0xffffffffu, {0.f, 1.f}},
            {{-1.f, 1.f, 0.00001f, 1.f}, 0xffffffffu, {0.f, 0.f}},
            {{1.f, -1.f, 0.00001f, 1.f}, 0xffffffffu, {1.f, 1.f}},
            {{1.f, 1.f, 0.00001f, 1.f}, 0xffffffffu, {1.f, 0.f}},
        }};
        if (!create_uploaded_buffer(sun_volume_vertices.data(),
                sizeof(sun_volume_vertices),
                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                "R4 sun volume quad", new_sun_volume_vertex_buffer,
                new_sun_volume_vertex_memory))
        {
            clean_new_swapchain();
            return Status::Fatal;
        }

        new_surface_copy_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> surface_copy_layouts(
            new_images.size(), surface_copy_layout_);
        const VkDescriptorSetAllocateInfo surface_copy_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount =
                static_cast<std::uint32_t>(surface_copy_layouts.size()),
            .pSetLayouts = surface_copy_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &surface_copy_descriptor_info,
                new_surface_copy_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 combine)"))
        {
            new_surface_copy_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo surface_copy_constants = {
            .buffer = tree_static_globals_buffer_,
            .offset = 0,
            .range = sizeof(R4StaticGlobalsBlock),
        };
        const VkDescriptorBufferInfo combine_globals = {
            .buffer = combine_globals_buffer_,
            .offset = 0,
            .range = sizeof(CombineGlobalsBlock),
        };
        const VkDescriptorImageInfo combine_nofilter_sampler = {
            .sampler = point_clamp_sampler_,
        };
        const VkDescriptorImageInfo combine_rtlinear_sampler = {
            .sampler = clamp_sampler_,
        };
        const VkDescriptorImageInfo combine_material_sampler = {
            .sampler = clamp_sampler_,
        };
        const VkDescriptorImageInfo combine_material_lut = {
            .imageView = material_lut_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        const VkDescriptorImageInfo neutral_2d = {
            .imageView = neutral_light_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        const VkDescriptorImageInfo neutral_environment = {
            .imageView = neutral_environment_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        for (std::size_t index = 0;
             index < new_surface_copy_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo position = {
                .imageView = new_gbuffer_position_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const VkDescriptorImageInfo albedo = {
                .imageView = new_gbuffer_albedo_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const VkDescriptorImageInfo accumulator = {
                .imageView = new_light_accumulator_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 14> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 2,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &surface_copy_constants},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &combine_nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 4,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &combine_rtlinear_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 24,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &combine_material_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 27,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &albedo},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 28,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &accumulator},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 30,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &combine_material_lut},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 33,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_2d},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &combine_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 43,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_environment},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 44,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_environment},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 46,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_2d},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_surface_copy_descriptor_sets[index],
                 .dstBinding = 47,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &combine_nofilter_sampler},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_point_light_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> point_light_layouts(
            new_images.size(), point_light_layout_);
        const VkDescriptorSetAllocateInfo point_light_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount =
                static_cast<std::uint32_t>(point_light_layouts.size()),
            .pSetLayouts = point_light_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &point_light_descriptor_info,
                new_point_light_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 point light)"))
        {
            new_point_light_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo light_transforms = {
            .buffer = deferred_transform_buffer_,
            .range = sizeof(DeferredStaticTransformBlock),
        };
        const VkDescriptorBufferInfo light_static_globals = {
            .buffer = tree_static_globals_buffer_,
            .range = sizeof(R4StaticGlobalsBlock),
        };
        const VkDescriptorBufferInfo dynamic_light = {
            .buffer = dynamic_light_buffer_,
            .range = sizeof(DynamicLightBlock),
        };
        const VkDescriptorBufferInfo light_volume_globals = {
            .buffer = tree_constants_buffer_,
            .range = sizeof(LightVolumeGlobalsBlock),
        };
        const VkDescriptorImageInfo nofilter_sampler = {
            .sampler = point_clamp_sampler_,
        };
        const VkDescriptorImageInfo material_sampler = {
            .sampler = clamp_sampler_,
        };
        const VkDescriptorImageInfo material_lut = {
            .imageView = material_lut_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        for (std::size_t index = 0;
             index < new_point_light_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo position_image = {
                .imageView = new_gbuffer_position_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 9> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 0,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_transforms},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 2,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 24,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &material_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position_image},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 30,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &material_lut},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 41,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &dynamic_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_volume_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_point_light_descriptor_sets[index],
                 .dstBinding = 60,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_volume_globals},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_spot_light_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> spot_light_layouts(
            new_images.size(), spot_light_layout_);
        const VkDescriptorSetAllocateInfo spot_light_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount =
                static_cast<std::uint32_t>(spot_light_layouts.size()),
            .pSetLayouts = spot_light_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &spot_light_descriptor_info,
                new_spot_light_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 spot light)"))
        {
            new_spot_light_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo spot_globals = {
            .buffer = tree_constants_buffer_,
            .range = sizeof(SpotLightGlobalsBlock),
        };
        const VkDescriptorImageInfo rtlinear_sampler = {
            .sampler = clamp_sampler_,
        };
        const VkDescriptorImageInfo neutral_light = {
            .imageView = neutral_light_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        for (std::size_t index = 0;
             index < new_spot_light_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo position_image = {
                .imageView = new_gbuffer_position_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 11> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 0,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_transforms},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 4,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 5,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &rtlinear_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &material_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 26,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position_image},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 30,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 31,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &material_lut},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &dynamic_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 43,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &spot_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_spot_light_descriptor_sets[index],
                 .dstBinding = 60,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_volume_globals},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_shadowed_spot_descriptor_sets.resize(
            new_images.size() * spot_shadow_pages_.size(),
            VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout>
            shadowed_spot_layouts(
                new_shadowed_spot_descriptor_sets.size(),
                shadowed_spot_layout_);
        const VkDescriptorSetAllocateInfo
            shadowed_spot_descriptor_info = {
                .sType =
                    VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                .descriptorPool = descriptor_pool_,
                .descriptorSetCount = static_cast<std::uint32_t>(
                    shadowed_spot_layouts.size()),
                .pSetLayouts = shadowed_spot_layouts.data(),
            };
        if (!check(vkAllocateDescriptorSets(device_,
                &shadowed_spot_descriptor_info,
                new_shadowed_spot_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 shadowed spot light)"))
        {
            new_shadowed_spot_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorImageInfo shadowed_spot_sampler = {
            .sampler = shadow_compare_sampler_,
        };
        for (std::size_t index = 0;
             index < new_shadowed_spot_descriptor_sets.size(); ++index)
        {
            const std::size_t image_index =
                index % new_images.size();
            const std::size_t page_index =
                index / new_images.size();
            const VkDescriptorImageInfo shadowed_spot_shadow = {
                .imageView = spot_shadow_pages_[page_index].view,
                .imageLayout =
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const VkDescriptorImageInfo position_image = {
                .imageView =
                    new_gbuffer_position_views[image_index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 13> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 0,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &shadowed_spot_shadow},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 4,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 5,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &rtlinear_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &material_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 26,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position_image},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 30,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 31,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &material_lut},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &dynamic_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 43,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &spot_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 45,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &shadowed_spot_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 60,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_volume_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_shadowed_spot_descriptor_sets[index],
                 .dstBinding = 61,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_transforms},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_sun_mask_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> sun_mask_layouts(
            new_images.size(), sun_mask_layout_);
        VkDescriptorSetAllocateInfo sun_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount =
                static_cast<std::uint32_t>(sun_mask_layouts.size()),
            .pSetLayouts = sun_mask_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &sun_descriptor_info,
                new_sun_mask_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 sun mask)"))
        {
            new_sun_mask_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        for (std::size_t index = 0;
             index < new_sun_mask_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo position_image = {
                .imageView = new_gbuffer_position_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 4> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_mask_descriptor_sets[index],
                 .dstBinding = 2,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_mask_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_mask_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position_image},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_mask_descriptor_sets[index],
                 .dstBinding = 41,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &dynamic_light},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_sun_light_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> sun_light_layouts(
            new_images.size(), sun_light_layout_);
        sun_descriptor_info.descriptorSetCount =
            static_cast<std::uint32_t>(sun_light_layouts.size());
        sun_descriptor_info.pSetLayouts = sun_light_layouts.data();
        if (!check(vkAllocateDescriptorSets(device_,
                &sun_descriptor_info,
                new_sun_light_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 sun light)"))
        {
            new_sun_light_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo sun_globals = {
            .buffer = tree_constants_buffer_,
            .range = sizeof(SunLightGlobalsBlock),
        };
        const VkDescriptorImageInfo sun_shadow = {
            .imageView = spot_shadow_pages_.front().view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        const VkDescriptorImageInfo shadow_sampler = {
            .sampler = shadow_compare_sampler_,
        };
        for (std::size_t index = 0;
             index < new_sun_light_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo position_image = {
                .imageView = new_gbuffer_position_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 13> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 0,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &sun_shadow},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 3,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 4,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &nofilter_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 6,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &rtlinear_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 25,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &material_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 26,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &position_image},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 30,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 31,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &material_lut},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &dynamic_light},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 43,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &sun_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 45,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &shadow_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 60,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_transforms},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_sun_light_descriptor_sets[index],
                 .dstBinding = 61,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_volume_globals},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_emissive_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> emissive_layouts(
            new_images.size(), emissive_layout_);
        VkDescriptorSetAllocateInfo emissive_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount =
                static_cast<std::uint32_t>(emissive_layouts.size()),
            .pSetLayouts = emissive_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &emissive_descriptor_info,
                new_emissive_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 emissive)"))
        {
            new_emissive_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo emissive_params = {
            .buffer = tree_constants_buffer_,
            .range = sizeof(EmissiveGlobalsBlock),
        };
        for (VkDescriptorSet descriptor_set :
             new_emissive_descriptor_sets)
        {
            const std::array<VkWriteDescriptorSet, 2> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = descriptor_set,
                 .dstBinding = 0,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &emissive_params},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = descriptor_set,
                 .dstBinding = 60,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &light_transforms},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        new_post_combine_descriptor_sets.resize(
            new_images.size(), VK_NULL_HANDLE);
        const std::vector<VkDescriptorSetLayout> post_combine_layouts(
            new_images.size(), post_combine_layout_);
        const VkDescriptorSetAllocateInfo post_combine_descriptor_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount = static_cast<std::uint32_t>(
                post_combine_layouts.size()),
            .pSetLayouts = post_combine_layouts.data(),
        };
        if (!check(vkAllocateDescriptorSets(device_,
                &post_combine_descriptor_info,
                new_post_combine_descriptor_sets.data()),
                "vkAllocateDescriptorSets(R4 combine_2_NAA)"))
        {
            new_post_combine_descriptor_sets.clear();
            clean_new_swapchain();
            return Status::Fatal;
        }
        const VkDescriptorBufferInfo post_static_globals = {
            .buffer = tree_static_globals_buffer_,
            .range = R4StaticGlobalsSize,
        };
        const VkDescriptorBufferInfo post_globals = {
            .buffer = post_combine_globals_buffer_,
            .range = sizeof(PostCombineGlobalsBlock),
        };
        const VkDescriptorImageInfo post_sampler = {
            .sampler = clamp_sampler_,
        };
        const VkDescriptorImageInfo neutral_bloom = {
            .imageView = neutral_black_view_,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        for (std::size_t index = 0;
             index < new_post_combine_descriptor_sets.size(); ++index)
        {
            const VkDescriptorImageInfo scene_color = {
                .imageView = new_scene_color_views[index],
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            const std::array<VkWriteDescriptorSet, 5> writes = {{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_post_combine_descriptor_sets[index],
                 .dstBinding = 2,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &post_static_globals},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_post_combine_descriptor_sets[index],
                 .dstBinding = 4,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
                 .pImageInfo = &post_sampler},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_post_combine_descriptor_sets[index],
                 .dstBinding = 31,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &neutral_bloom},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_post_combine_descriptor_sets[index],
                 .dstBinding = 32,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                 .pImageInfo = &scene_color},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .dstSet = new_post_combine_descriptor_sets[index],
                 .dstBinding = 42,
                 .descriptorCount = 1,
                 .descriptorType =
                     VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pBufferInfo = &post_globals},
            }};
            vkUpdateDescriptorSets(device_,
                static_cast<std::uint32_t>(writes.size()), writes.data(),
                0, nullptr);
        }

        for (std::size_t index = 0; index < new_images.size(); ++index)
        {
            const std::array<VkImageView, 5> framebuffer_attachments = {
                new_scene_color_views[index],
                new_gbuffer_position_views[index],
                new_gbuffer_albedo_views[index],
                new_depth_views[index],
                new_light_accumulator_views[index],
            };
            VkFramebufferCreateInfo framebuffer_info = {
                .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                .renderPass = new_render_pass,
                .attachmentCount =
                    static_cast<std::uint32_t>(framebuffer_attachments.size()),
                .pAttachments = framebuffer_attachments.data(),
                .width = extent.width,
                .height = extent.height,
                .layers = 1,
            };
            if (!check(vkCreateFramebuffer(device_, &framebuffer_info, nullptr, &new_framebuffers[index]),
                    "vkCreateFramebuffer"))
            {
                clean_new_swapchain();
                return Status::Fatal;
            }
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
            format.format, new_images, std::move(new_image_views)) ||
        !new_frame_resources.adopt_owned(R5FrameResource::SceneColor,
            scene_color_format, std::move(new_scene_color_images),
            std::move(new_scene_color_memories),
            std::move(new_scene_color_views)) ||
        !new_frame_resources.adopt_owned(
            R5FrameResource::PositionNormalMaterial,
            gbuffer_position_format,
            std::move(new_gbuffer_position_images),
            std::move(new_gbuffer_position_memories),
            std::move(new_gbuffer_position_views)) ||
        !new_frame_resources.adopt_owned(
            R5FrameResource::AlbedoGloss, gbuffer_albedo_format,
            std::move(new_gbuffer_albedo_images),
            std::move(new_gbuffer_albedo_memories),
            std::move(new_gbuffer_albedo_views)) ||
        !new_frame_resources.adopt_owned(
            R5FrameResource::LightAccumulator,
            light_accumulator_format,
            std::move(new_light_accumulator_images),
            std::move(new_light_accumulator_memories),
            std::move(new_light_accumulator_views)) ||
        !new_frame_resources.adopt_owned(R5FrameResource::DepthCoverage,
            depth_format, std::move(new_depth_images),
            std::move(new_depth_memories), std::move(new_depth_views)) ||
        !new_frame_resources.complete_for(
            new_frame_recipe_description, frame_recipe_diagnostics))
    {
        clean_new_swapchain();
        return fail("create_swapchain", VK_ERROR_INITIALIZATION_FAILED,
            frame_recipe_diagnostics.empty() ?
                "Failed to adopt the R5 frame-resource candidate" :
                frame_recipe_diagnostics.c_str());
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
    luminance_supported_ = luminance_supported;
    observed_extent_ = state.pixel_extent;
    images_ = std::move(new_images);
    frame_resources_ = std::move(new_frame_resources);
    frame_recipe_ = std::move(new_frame_recipe);
    render_pass_ = new_render_pass;
    new_render_pass = VK_NULL_HANDLE;
    surface_copy_pipeline_ = new_surface_copy_pipeline;
    new_surface_copy_pipeline = VK_NULL_HANDLE;
    surface_copy_vertex_buffer_ = new_surface_copy_vertex_buffer;
    new_surface_copy_vertex_buffer = VK_NULL_HANDLE;
    surface_copy_vertex_memory_ = new_surface_copy_vertex_memory;
    new_surface_copy_vertex_memory = VK_NULL_HANDLE;
    surface_copy_descriptor_sets_ =
        std::move(new_surface_copy_descriptor_sets);
    post_combine_pipeline_ = new_post_combine_pipeline;
    new_post_combine_pipeline = VK_NULL_HANDLE;
    post_combine_vertex_buffer_ = new_post_combine_vertex_buffer;
    new_post_combine_vertex_buffer = VK_NULL_HANDLE;
    post_combine_vertex_memory_ = new_post_combine_vertex_memory;
    new_post_combine_vertex_memory = VK_NULL_HANDLE;
    post_combine_descriptor_sets_ =
        std::move(new_post_combine_descriptor_sets);
    point_light_pipeline_ = new_point_light_pipeline;
    new_point_light_pipeline = VK_NULL_HANDLE;
    reflected_light_pipeline_ = new_reflected_light_pipeline;
    new_reflected_light_pipeline = VK_NULL_HANDLE;
    spot_light_pipeline_ = new_spot_light_pipeline;
    new_spot_light_pipeline = VK_NULL_HANDLE;
    shadowed_spot_light_pipeline_ =
        new_shadowed_spot_light_pipeline;
    new_shadowed_spot_light_pipeline = VK_NULL_HANDLE;
    light_mask_back_pipeline_ = new_light_mask_back_pipeline;
    new_light_mask_back_pipeline = VK_NULL_HANDLE;
    light_mask_front_pipeline_ = new_light_mask_front_pipeline;
    new_light_mask_front_pipeline = VK_NULL_HANDLE;
    sun_mask_pipeline_ = new_sun_mask_pipeline;
    new_sun_mask_pipeline = VK_NULL_HANDLE;
    sun_light_pipeline_ = new_sun_light_pipeline;
    new_sun_light_pipeline = VK_NULL_HANDLE;
    emissive_pipelines_ = new_emissive_pipelines;
    new_emissive_pipelines.fill(VK_NULL_HANDLE);
    sun_volume_vertex_buffer_ = new_sun_volume_vertex_buffer;
    new_sun_volume_vertex_buffer = VK_NULL_HANDLE;
    sun_volume_vertex_memory_ = new_sun_volume_vertex_memory;
    new_sun_volume_vertex_memory = VK_NULL_HANDLE;
    point_light_descriptor_sets_ =
        std::move(new_point_light_descriptor_sets);
    spot_light_descriptor_sets_ =
        std::move(new_spot_light_descriptor_sets);
    shadowed_spot_descriptor_sets_ =
        std::move(new_shadowed_spot_descriptor_sets);
    sun_mask_descriptor_sets_ =
        std::move(new_sun_mask_descriptor_sets);
    sun_light_descriptor_sets_ =
        std::move(new_sun_light_descriptor_sets);
    emissive_descriptor_sets_ =
        std::move(new_emissive_descriptor_sets);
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
    deferred_static_lmh_flat_pipeline_.pipeline = new_deferred_static_lmh_flat_pipeline;
    deferred_static_lmh_flat_pipeline_.render_pass = render_pass_;
    deferred_static_lmh_flat_pipeline_.vertex_stride = sizeof(VertexDeferredStaticLmh);
    const VertexLayout deferred_layout = vertex_deferred_static_lmh_layout();
    deferred_static_lmh_flat_pipeline_.attribute_count =
        static_cast<std::uint32_t>(deferred_layout.attribute_count);
    std::copy_n(deferred_layout.attributes, deferred_layout.attribute_count,
        deferred_static_lmh_flat_pipeline_.attributes.begin());
    deferred_static_lmh_flat_pipeline_.main_pass = new_main_pass;
    deferred_static_lmh_flat_pipeline_.draw_kind = WorldDrawKind::SampledOpaque;
    deferred_static_lmh_flat_pipeline_.topology = WorldTopology::TriangleList;
    deferred_static_lmh_flat_pipeline_.occupied =
        new_deferred_static_lmh_flat_pipeline != VK_NULL_HANDLE;
    new_deferred_static_lmh_flat_pipeline = VK_NULL_HANDLE;
    deferred_static_flat_pipeline_.pipeline = new_deferred_static_flat_pipeline;
    deferred_static_flat_pipeline_.render_pass = render_pass_;
    deferred_static_flat_pipeline_.vertex_stride = sizeof(VertexDeferredStaticLmh);
    const VertexLayout flat_layout = vertex_deferred_static_layout();
    deferred_static_flat_pipeline_.attribute_count =
        static_cast<std::uint32_t>(flat_layout.attribute_count);
    std::copy_n(flat_layout.attributes, flat_layout.attribute_count,
        deferred_static_flat_pipeline_.attributes.begin());
    deferred_static_flat_pipeline_.main_pass = new_main_pass;
    deferred_static_flat_pipeline_.draw_kind = WorldDrawKind::SampledOpaque;
    deferred_static_flat_pipeline_.topology = WorldTopology::TriangleList;
    deferred_static_flat_pipeline_.occupied =
        new_deferred_static_flat_pipeline != VK_NULL_HANDLE;
    new_deferred_static_flat_pipeline = VK_NULL_HANDLE;
    deferred_static_lmh_aref_flat_pipeline_ = deferred_static_lmh_flat_pipeline_;
    deferred_static_lmh_aref_flat_pipeline_.pipeline =
        new_deferred_static_lmh_aref_flat_pipeline;
    deferred_static_lmh_aref_flat_pipeline_.occupied =
        new_deferred_static_lmh_aref_flat_pipeline != VK_NULL_HANDLE;
    new_deferred_static_lmh_aref_flat_pipeline = VK_NULL_HANDLE;
    deferred_static_aref_flat_pipeline_ = deferred_static_flat_pipeline_;
    deferred_static_aref_flat_pipeline_.pipeline =
        new_deferred_static_aref_flat_pipeline;
    deferred_static_aref_flat_pipeline_.occupied =
        new_deferred_static_aref_flat_pipeline != VK_NULL_HANDLE;
    new_deferred_static_aref_flat_pipeline = VK_NULL_HANDLE;
    deferred_static_terrain_flat_pipeline_ = deferred_static_flat_pipeline_;
    deferred_static_terrain_flat_pipeline_.pipeline =
        new_deferred_static_terrain_flat_pipeline;
    deferred_static_terrain_flat_pipeline_.occupied =
        new_deferred_static_terrain_flat_pipeline != VK_NULL_HANDLE;
    new_deferred_static_terrain_flat_pipeline = VK_NULL_HANDLE;
    const auto publish_model_pipeline =
        [&](WorldPipelineResource& resource, VkPipeline& pipeline) {
            resource = deferred_static_flat_pipeline_;
            resource.pipeline = pipeline;
            const VertexLayout model_layout = vertex_deferred_model_layout();
            resource.vertex_stride = model_layout.stride;
            resource.attribute_count =
                static_cast<std::uint32_t>(model_layout.attribute_count);
            std::copy_n(model_layout.attributes, model_layout.attribute_count,
                resource.attributes.begin());
            resource.occupied = pipeline != VK_NULL_HANDLE;
            pipeline = VK_NULL_HANDLE;
        };
    publish_model_pipeline(
        deferred_model_flat_pipeline_, new_deferred_model_flat_pipeline);
    publish_model_pipeline(
        deferred_model_aref_flat_pipeline_, new_deferred_model_aref_flat_pipeline);
    const auto publish_tree_pipeline =
        [&](WorldPipelineResource& resource, VkPipeline& pipeline) {
            resource = deferred_static_flat_pipeline_;
            resource.pipeline = pipeline;
            const VertexLayout tree_layout = vertex_tree_layout();
            resource.vertex_stride = tree_layout.stride;
            resource.attribute_count =
                static_cast<std::uint32_t>(tree_layout.attribute_count);
            std::copy_n(tree_layout.attributes, tree_layout.attribute_count,
                resource.attributes.begin());
            resource.occupied = pipeline != VK_NULL_HANDLE;
            pipeline = VK_NULL_HANDLE;
        };
    publish_tree_pipeline(deferred_tree_wind_flat_pipeline_,
        new_deferred_tree_wind_flat_pipeline);
    publish_tree_pipeline(deferred_tree_static_flat_pipeline_,
        new_deferred_tree_static_flat_pipeline);
    publish_tree_pipeline(deferred_tree_wind_blend_flat_pipeline_,
        new_deferred_tree_wind_blend_flat_pipeline);
    publish_tree_pipeline(deferred_tree_static_blend_flat_pipeline_,
        new_deferred_tree_static_blend_flat_pipeline);
    deferred_lod_pipeline_ = deferred_static_flat_pipeline_;
    deferred_lod_pipeline_.pipeline = new_deferred_lod_pipeline;
    const VertexLayout lod_layout = vertex_lod_layout();
    deferred_lod_pipeline_.vertex_stride = lod_layout.stride;
    deferred_lod_pipeline_.attribute_count =
        static_cast<std::uint32_t>(lod_layout.attribute_count);
    std::copy_n(lod_layout.attributes, lod_layout.attribute_count,
        deferred_lod_pipeline_.attributes.begin());
    deferred_lod_pipeline_.occupied =
        new_deferred_lod_pipeline != VK_NULL_HANDLE;
    new_deferred_lod_pipeline = VK_NULL_HANDLE;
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
    framebuffers_ = std::move(new_framebuffers);
    command_buffers_ = std::move(new_commands);
    image_in_flight_ = std::move(new_image_in_flight);
    vsync_ = state.vsync;
    render_finished_ = std::move(new_render_finished);
    present_fences_ = std::move(new_present_fences);
    present_fence_pending_ = std::move(new_present_fence_pending);

    if (luminance_supported_ && !create_luminance_resources())
        return fail("create_luminance_resources",
            VK_ERROR_INITIALIZATION_FAILED,
            "R4 adaptive luminance resources could not be created");

    emit(DiagnosticSeverity::Info, recreation ? "recreate_swapchain" : "create_swapchain", VK_SUCCESS,
        "Swapchain %ux%u, color format %d, depth format %d, images %u, present mode %d, screenshots %s, adaptive luminance %s",
        extent.width, extent.height, static_cast<int>(swapchain_format_),
        static_cast<int>(frame_resources_.format(
            R5FrameResource::DepthCoverage)),
        static_cast<unsigned>(images_.size()), static_cast<int>(present_mode),
        swapchain_transfer_source_ ? "supported" : "unsupported",
        luminance_supported_ ? "supported" : "unsupported");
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
    texture_budget_reported_ = false;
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
            !create_pipeline_layout() || !create_spot_shadow_resources())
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
    const double frame_fence_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - profile_begin).count();
    save_picture_.frame_finished(frame_index_);
    collect_frame_profile(frame_index_);
    set_frame_profile_cpu(FrameProfileStage::FrameFenceWait, frame_fence_ms);
    canonical_geometry_arena_.begin_frame(frame_index_);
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
    deferred_transform_counts_[frame_index_] = 0;
    tree_constant_counts_[frame_index_] = 0;
    light_constant_counts_[frame_index_] = 0;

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
        image_index_ >= framebuffers_.size() || image_index_ >= image_in_flight_.size() ||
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
    lighting_subpass_active_ = false;
    forward_subpass_active_ = false;
    return Status::Success;
}

Status VulkanCore::begin_frame(const FrameWindowState& state) noexcept
{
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

MeshHandle VulkanCore::create_static_mesh(const StaticMeshData& mesh) noexcept
{
    if (!initialized_ || device_ == VK_NULL_HANDLE || fatal_ || frame_acquired_ ||
        validation_failed_.load(std::memory_order_relaxed) || !valid(validate_static_mesh(mesh)))
    {
        emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_INITIALIZATION_FAILED,
            "R5 static mesh data or Vulkan core state is invalid");
        return {};
    }

    MeshResource resource;
    VkBuffer staging_buffer = VK_NULL_HANDLE;
    R5VulkanAllocation staging_memory = VK_NULL_HANDLE;
    void* staging_mapped = nullptr;
    VkCommandBuffer command = VK_NULL_HANDLE;
    const auto cleanup = [&]() noexcept
    {
        if (command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, command_pool_, 1, &command);
        if (staging_mapped)
            memory_allocator_.unmap(staging_memory);
        if (staging_buffer != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, staging_buffer, nullptr);
        if (staging_memory != VK_NULL_HANDLE)
            memory_allocator_.free(staging_memory);
        destroy_mesh_resource(resource);
    };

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
        resource.index_bytes.assign(mesh.index_bytes.data, mesh.index_bytes.data + mesh.index_bytes.size);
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
        std::vector<std::uint32_t> canonical_indices;
        canonical_indices.reserve(resource.index_count);
        const std::uint32_t source_index_size =
            index_format_size(resource.index_format);
        for (std::uint32_t index = 0; index != resource.index_count; ++index)
        {
            const std::byte* source = resource.index_bytes.data() +
                static_cast<std::size_t>(index) * source_index_size;
            std::uint32_t value = 0;
            if (resource.index_format == IndexFormat::Uint16)
            {
                std::uint16_t narrow = 0;
                std::memcpy(&narrow, source, sizeof(narrow));
                value = narrow;
            }
            else
                std::memcpy(&value, source, sizeof(value));
            canonical_indices.push_back(value);
        }
        if (!canonical_vertices.empty())
        {
            std::string arena_diagnostics;
            if (!canonical_geometry_arena_.stage(canonical_vertices,
                    std::as_bytes(std::span(canonical_indices)),
                    resource.canonical_addresses, arena_diagnostics))
            {
                cleanup();
                emit(DiagnosticSeverity::Error, "canonical geometry arena",
                    VK_ERROR_OUT_OF_DEVICE_MEMORY, "%s",
                    arena_diagnostics.c_str());
                return {};
            }
        }

        const VkDeviceSize vertex_bytes = static_cast<VkDeviceSize>(mesh.vertex_bytes.size);
        const VkDeviceSize index_bytes = static_cast<VkDeviceSize>(mesh.index_bytes.size);
        const VkDeviceSize vertex_copy_size = align_up_saturated(vertex_bytes, 4);
        const VkDeviceSize index_offset = align_up_saturated(vertex_copy_size, 4);
        const VkDeviceSize index_copy_size = align_up_saturated(index_bytes, 4);
        if (vertex_copy_size == std::numeric_limits<VkDeviceSize>::max() ||
            index_offset == std::numeric_limits<VkDeviceSize>::max() ||
            index_copy_size == std::numeric_limits<VkDeviceSize>::max() ||
            index_offset > std::numeric_limits<VkDeviceSize>::max() - index_copy_size)
        {
            cleanup();
            emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_OUT_OF_DEVICE_MEMORY,
                "R5 static mesh staging layout overflows Vulkan device-size limits");
            return {};
        }
        const VkDeviceSize staging_size = index_offset + index_copy_size;
        if (staging_size > std::numeric_limits<std::size_t>::max())
        {
            cleanup();
            emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_OUT_OF_HOST_MEMORY,
                "R5 static mesh staging payload exceeds host address-size limits");
            return {};
        }

        const auto create_device_buffer =
            [&](VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer &buffer,
                R5VulkanAllocation &memory, const char *label) noexcept -> bool {
          VkBufferCreateInfo buffer_info = {
              .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
              .size = size,
              .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | usage,
              .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
          };
          if (!check(vkCreateBuffer(device_, &buffer_info, nullptr, &buffer),
                     label))
            return false;
          return check(memory_allocator_.allocate_for_buffer(buffer,
                           R5VulkanMemoryUsage::Device, label, memory),
              label);
        };

        if (!create_device_buffer(vertex_copy_size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                resource.vertex_buffer, resource.vertex_memory, "create static vertex buffer") ||
            !create_device_buffer(index_copy_size, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                resource.index_buffer, resource.index_memory, "create static index buffer"))
        {
            cleanup();
            return {};
        }

        VkBufferCreateInfo staging_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = staging_size,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        };
        if (!check(vkCreateBuffer(device_, &staging_info, nullptr, &staging_buffer),
                "vkCreateBuffer(static mesh staging)"))
        {
            cleanup();
            return {};
        }
        VkMemoryPropertyFlags staging_flags = 0;
        if (!check(memory_allocator_.allocate_for_buffer(staging_buffer,
                R5VulkanMemoryUsage::Upload, "static mesh staging",
                staging_memory), "VMA allocate(static mesh staging)") ||
            !check(memory_allocator_.map(staging_memory, &staging_mapped),
                "vmaMapMemory(static mesh staging)"))
        {
            cleanup();
            return {};
        }
        staging_flags = staging_memory.properties;
        std::memset(staging_mapped, 0, static_cast<std::size_t>(staging_size));
        std::memcpy(staging_mapped, mesh.vertex_bytes.data, mesh.vertex_bytes.size);
        std::memcpy(static_cast<std::byte*>(staging_mapped) + index_offset,
            mesh.index_bytes.data, mesh.index_bytes.size);
        if (!(staging_flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
        {
          if (!check(memory_allocator_.flush(staging_memory),
                     "vmaFlushAllocation(static mesh staging)")) {
            cleanup();
            return {};
          }
        }
        memory_allocator_.unmap(staging_memory);
        staging_mapped = nullptr;

        VkCommandBufferAllocateInfo command_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = command_pool_,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        if (!check(vkAllocateCommandBuffers(device_, &command_info, &command),
                "vkAllocateCommandBuffers(static mesh upload)"))
        {
            cleanup();
            return {};
        }
        VkCommandBufferBeginInfo begin_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
        };
        if (!check(vkBeginCommandBuffer(command, &begin_info), "vkBeginCommandBuffer(static mesh upload)"))
        {
            cleanup();
            return {};
        }
        const VkBufferCopy vertex_copy = {
            .srcOffset = 0,
                .dstOffset = 0,
                .size = vertex_copy_size};
        const VkBufferCopy index_copy = {
            .srcOffset = index_offset,
                .dstOffset = 0,
                .size = index_copy_size};
        vkCmdCopyBuffer(command, staging_buffer, resource.vertex_buffer, 1, &vertex_copy);
        vkCmdCopyBuffer(command, staging_buffer, resource.index_buffer, 1, &index_copy);

        std::array<VkBufferMemoryBarrier, 2> upload_barriers = {};
        upload_barriers[0].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        upload_barriers[0].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        upload_barriers[0].dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT;
        upload_barriers[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        upload_barriers[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        upload_barriers[0].buffer = resource.vertex_buffer;
        upload_barriers[0].offset = 0;
        upload_barriers[0].size = vertex_copy_size;
        upload_barriers[1].sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        upload_barriers[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        upload_barriers[1].dstAccessMask = VK_ACCESS_INDEX_READ_BIT;
        upload_barriers[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        upload_barriers[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        upload_barriers[1].buffer = resource.index_buffer;
        upload_barriers[1].offset = 0;
        upload_barriers[1].size = index_copy_size;
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0,
            0, nullptr, static_cast<std::uint32_t>(upload_barriers.size()), upload_barriers.data(), 0, nullptr);

        if (!immediate_submit(command))
        {
            cleanup();
            return {};
        }
        vkFreeCommandBuffers(device_, command_pool_, 1, &command);
        command = VK_NULL_HANDLE;
        vkDestroyBuffer(device_, staging_buffer, nullptr);
        staging_buffer = VK_NULL_HANDLE;
        memory_allocator_.free(staging_memory);
        staging_memory = VK_NULL_HANDLE;

        resource.occupied = true;
        for (std::uint32_t slot = 0; slot < meshes_.size(); ++slot)
        {
            if (meshes_[slot].occupied)
                continue;
            resource.generation =
                meshes_[slot].generation == 0 ? 1 : meshes_[slot].generation;
            meshes_[slot] = std::move(resource);
            return { resource_owner_, slot, meshes_[slot].generation };
        }
        if (meshes_.size() >= MeshHandle::InvalidSlot)
        {
            cleanup();
            emit(DiagnosticSeverity::Error, "create_static_mesh", VK_ERROR_TOO_MANY_OBJECTS,
                "R5 mesh handle storage is exhausted");
            return {};
        }
        const std::size_t slot = meshes_.size();
        if (slot < retired_mesh_generations_.size())
            resource.generation = retired_mesh_generations_[slot] == 0 ? 1 : retired_mesh_generations_[slot];
        meshes_.push_back(std::move(resource));
        return { resource_owner_, static_cast<std::uint32_t>(slot), meshes_.back().generation };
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
    const VkResult idle_result = wait_device_idle();
    if (idle_result != VK_SUCCESS)
    {
        fail("vkDeviceWaitIdle(destroy_mesh)", idle_result,
            "Vulkan device wait failed during mesh destruction");
        return false;
    }
    destroy_mesh_resource(mesh);
    if (++mesh.generation == 0)
        mesh.generation = 1;
    return true;
}

bool VulkanCore::validate_geometry_slice(MeshHandle handle, const GeometrySlice& slice) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid_handle_value(handle) || handle.owner != resource_owner_ || handle.slot >= meshes_.size())
        return false;
    const MeshResource& mesh = meshes_[handle.slot];
    return mesh.occupied && mesh.generation == handle.generation &&
        mesh.vertex_buffer != VK_NULL_HANDLE && mesh.vertex_memory != VK_NULL_HANDLE &&
        mesh.index_buffer != VK_NULL_HANDLE && mesh.index_memory != VK_NULL_HANDLE &&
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
        mesh.vertex_buffer == VK_NULL_HANDLE ||
        mesh.vertex_memory == VK_NULL_HANDLE ||
        mesh.index_buffer == VK_NULL_HANDLE ||
        mesh.index_memory == VK_NULL_HANDLE ||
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

bool VulkanCore::record_indexed_draw(const IndexedDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || !forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() || !validate_indexed_draw(draw))
    {
        emit(DiagnosticSeverity::Error, "record_indexed_draw", VK_ERROR_INITIALIZATION_FAILED,
            "R5 indexed draw packet or world-pipeline ownership is invalid, stale, or incompatible");
        return false;
    }

    const MeshResource& mesh = meshes_[draw.mesh.slot];
    const WorldPipelineResource& pipeline = draw.pipeline.slot == 0 ?
        bootstrap_world_pipeline_ : bootstrap_sampled_opaque_pipeline_;
    VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
    switch (mesh.index_format)
    {
    case IndexFormat::Uint16: index_type = VK_INDEX_TYPE_UINT16; break;
    case IndexFormat::Uint32: index_type = VK_INDEX_TYPE_UINT32; break;
    default: return false;
    }
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkDeviceSize vertex_offset = 0;
    if (!set_render_domain(draw.domain))
        return false;
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.pipeline);
    const VkRect2D full_scissor = {
        .offset = {
            .x = 0,
            .y = 0},
                                   .extent = swapchain_extent_};
    vkCmdSetScissor(command, 0, 1, &full_scissor);
    if (draw.draw_kind == WorldDrawKind::SampledOpaque)
    {
        const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[draw.material.slot];
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 1,
            &material.descriptor_set, 0, nullptr);
    }
    vkCmdBindVertexBuffers(command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
    vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
    vkCmdPushConstants(command, pipeline_layout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
        sizeof(Matrix4x4), draw.mvp.elements);
    vkCmdDrawIndexed(command, draw.index_count, 1, draw.first_index, draw.vertex_offset, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::ensure_gameplay_upload_capacity(
    GameplayUploadFrame& upload, VkDeviceSize capacity,
    std::string& diagnostics)
{
    if (upload.buffer != VK_NULL_HANDLE && upload.capacity >= capacity)
        return true;
    constexpr VkDeviceSize initial_capacity = 4U * 1024U * 1024U;
    constexpr VkDeviceSize minimum_growth = 16U * 1024U * 1024U;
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
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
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
    upload.static_revision = 0;
    return true;
}

void VulkanCore::omit_unusable_gameplay_resources()
{
    const auto mesh_usable = [this](std::uint32_t slot)
    {
        return slot < meshes_.size() && meshes_[slot].occupied &&
            meshes_[slot].canonical_addresses.vertices != 0 &&
            meshes_[slot].canonical_addresses.indices != 0;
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
        if (slot >= sampled_opaque_materials_.size() ||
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
    const std::uint32_t omitted = omit_unusable_r5_gameplay_draws(gameplay_scene_,
        [&](const R5GpuDrawRecord& draw)
        {
            const bool geometry_usable =
                (draw.flags & R5GameplayDrawDynamicGeometry) != 0 ?
                draw.geometry_index < gameplay_scene_.dynamic_geometries.size() :
                mesh_usable(draw.geometry_index);
            return geometry_usable && material_usable(draw.material_index);
        });
    for (R5GpuLightRecord& light : gameplay_scene_.lights)
    {
        if (!material_usable(light.projected_material))
            light.projected_material = R5GameplayInvalidIndex;
    }
    const R5DrawRange distortion =
        r5_stream_draws(gameplay_scene_.draws, R5OrderedStream::Distortion);
    // Without distortion the mask keeps the content of an earlier frame.
    auto& settings = gameplay_scene_.frame.renderer_settings1;
    settings[2] = distortion.first != distortion.end ? 1 : 0;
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

bool VulkanCore::upload_gameplay_scene(std::string& diagnostics)
{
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
    for (const R5GpuDrawRecord& draw : gameplay_scene_.draws)
    {
        if ((draw.flags & R5GameplayDrawDynamicGeometry) != 0)
            continue;
        geometry_generations[draw.geometry_index] =
            meshes_[draw.geometry_index].generation;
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
    for (const R5GpuDrawRecord& draw : gameplay_scene_.draws)
    {
        material_generations[draw.material_index] = sampled_opaque_materials_[draw.material_index].generation;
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
            if (mesh.canonical_addresses.vertices == 0 ||
                mesh.canonical_addresses.indices == 0)
            {
                diagnostics =
                    "Gameplay mesh slot has no canonical device address";
                return false;
            }
            candidate.geometries[slot] = {
                0, 12U, 16U, 24U, 0, 0, sizeof(R5CanonicalVertex),
                0, mesh.vertex_count, mesh.index_count, 0, 0,
                mesh.canonical_addresses.vertices,
                mesh.canonical_addresses.indices};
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
            material.texture_and_sampler[0] = texture_binding ? texture.gameplay_descriptor_index : 0;
            const bool lod = source.recipe == R4MaterialRecipe::Lod;
            material.texture_and_sampler[1] =
                lod && texture_binding && valid_handle_value(source.lightmap) ?
                    textures_[source.lightmap.slot].gameplay_descriptor_index :
                    R5GameplayInvalidIndex;
            material.texture_and_sampler[4] =
                texture_binding && valid_handle_value(source.lightmap) ?
                    textures_[source.lightmap.slot].gameplay_descriptor_index :
                    material.texture_and_sampler[0];
            material.texture_and_sampler[7] = 0;
            if (source.recipe != R4MaterialRecipe::Terrain)
            {
                // Until a texture arrives, its slot shows a neutral color that is
                // no normal. The surface goes without it until then.
                const auto surface_texture = [&](R4SurfaceTexture kind) {
                    const TextureHandle handle = source.surface_textures
                        .handles[static_cast<std::size_t>(kind)];
                    return texture_binding && sampled_image_ready(handle) ?
                        textures_[handle.slot].gameplay_descriptor_index :
                        R5GameplayInvalidIndex;
                };
                if (!lod)
                    material.texture_and_sampler[1] = surface_texture(R4SurfaceTexture::Bump);
                material.texture_and_sampler[2] = surface_texture(R4SurfaceTexture::Detail);
                material.texture_and_sampler[3] = surface_texture(R4SurfaceTexture::DetailBump);
                material.texture_and_sampler[5] = surface_texture(R4SurfaceTexture::BumpError);
                material.texture_and_sampler[6] =
                    surface_texture(R4SurfaceTexture::DetailBumpError);
                material.light_texture = surface_texture(R4SurfaceTexture::Light);
            }
            else
            {
                for (std::size_t texture_index = 0;
                     texture_index != source.surface_textures.handles.size();
                     ++texture_index)
                {
                    const TextureHandle terrain_handle =
                        source.surface_textures.handles[texture_index];
                    material.terrain_textures[texture_index] =
                        texture_binding ?
                            textures_[terrain_handle.slot].gameplay_descriptor_index :
                            0;
                }
            }
            material.flags = static_cast<std::uint32_t>(source.recipe);
            if (!lod && valid_handle_value(source.lightmap))
                material.flags |= R5GpuMaterialLightmapped;
            const bool alpha_test = lod ||
                source.recipe == R4MaterialRecipe::AlphaTest ||
                source.recipe == R4MaterialRecipe::TreeWindBlend ||
                source.recipe == R4MaterialRecipe::TreeStaticBlend;
            material.alpha_mode = alpha_test ? 1U : 0U;
            // R4 lod.ps clips at 96/255, and everything else at def_aref.
            material.alpha_reference = lod ? 96.f / 255.f : alpha_test ? 200.f / 255.f : 0.f;
            material.detail_scale = source.surface_textures.detail_scale;
            // R4 sload.h.
            material.parallax_height =
                source.surface_textures.steep_parallax ? .013f * 1.2f : 0.f;
            // def_gloss of R4. Terrain and bump maps replace it with their own.
            material.gloss_factor = 2.f / 255.f;
            // R4 lod.ps leaves the material at coordinate 0.
            material.material_coordinate =
                lod ? 0.f : r4_material_coordinate(source.lighting.thm_material);
            material.emissive_light = source.lighting.emissive_light;
        }
        candidate.descriptor_generation = descriptor_generation;
        if (++candidate.revision == 0)
            candidate.revision = 1;
        candidate.valid = true;
    }
    set_frame_profile_cpu(FrameProfileStage::SceneCacheBuild,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    const std::vector<R5GpuGeometryRecord>& geometries = gameplay_static_cache_.geometries;
    const std::vector<R5GpuMaterialRecord>& materials = gameplay_static_cache_.materials;
    const std::vector<R5GpuGeometryRecord>& dynamic_geometries =
        gameplay_scene_.dynamic_geometries;
    const std::vector<R5CanonicalVertex>& dynamic_vertices =
        gameplay_scene_.dynamic_vertices;
    const std::vector<std::uint32_t>& dynamic_indices =
        gameplay_scene_.dynamic_indices;
    std::array<std::byte, sizeof(R5GpuLightRecord)> neutral_light = {};
    std::array<std::byte, 48> neutral_skin = {};
    struct Segment
    {
        std::string source;
        const void* data = nullptr;
        VkDeviceSize offset = 0;
        VkDeviceSize size = 0;
        std::size_t data_size = 0;
        bool static_data = false;
    };
    std::vector<Segment> frame_segments;
    const VkDeviceSize alignment =
        std::max<VkDeviceSize>(16, physical_device_properties_.limits.minStorageBufferOffsetAlignment);
    VkDeviceSize frame_capacity = 0;
    const auto append = [&](std::vector<Segment>& segments,
                            VkDeviceSize& required_capacity,
                            std::string source, const void* data,
                            std::size_t data_size, VkDeviceSize reservation,
                            bool static_data) {
        const VkDeviceSize offset = align_up_saturated(required_capacity, alignment);
        const VkDeviceSize stored_size = std::max<VkDeviceSize>(data_size, 16);
        reservation = std::max(reservation, stored_size);
        required_capacity = offset + reservation;
        segments.push_back({std::move(source), data, offset, stored_size, data_size, static_data});
    };
    append(frame_segments, frame_capacity, "builtin.frame.data",
           &gameplay_scene_.frame, sizeof(gameplay_scene_.frame),
           sizeof(gameplay_scene_.frame), false);
    append(frame_segments, frame_capacity, "builtin.frame.sunShadowData",
           &gameplay_scene_.sun_shadow, sizeof(gameplay_scene_.sun_shadow),
           sizeof(gameplay_scene_.sun_shadow), false);
    append(frame_segments, frame_capacity, "builtin.scene.instances", gameplay_scene_.instances.data(),
           gameplay_scene_.instances.size() * sizeof(R5GpuInstanceRecord),
           static_cast<VkDeviceSize>(R5GameplayMaxDraws) * sizeof(R5GpuInstanceRecord), false);
    append(frame_segments, frame_capacity, "builtin.scene.draws", gameplay_scene_.draws.data(), gameplay_scene_.draws.size() * sizeof(R5GpuDrawRecord),
           static_cast<VkDeviceSize>(R5GameplayMaxDraws) * sizeof(R5GpuDrawRecord), false);
    append(frame_segments, frame_capacity, "builtin.scene.dynamicGeometries", dynamic_geometries.data(),
           dynamic_geometries.size() * sizeof(R5GpuGeometryRecord),
           static_cast<VkDeviceSize>(R5GameplayMaxDraws) * sizeof(R5GpuGeometryRecord), false);
    append(frame_segments, frame_capacity, "builtin.scene.dynamicIndexData", dynamic_indices.data(),
           dynamic_indices.size() * sizeof(std::uint32_t),
           static_cast<VkDeviceSize>(R5GameplayMaxDraws) * 3U * sizeof(std::uint32_t), false);
    append(frame_segments, frame_capacity, "builtin.scene.dynamicVertexData", dynamic_vertices.data(),
           dynamic_vertices.size() * sizeof(R5CanonicalVertex),
           static_cast<VkDeviceSize>(R5GameplayMaxDraws) * 3U * sizeof(R5CanonicalVertex), false);
    append(frame_segments, frame_capacity, "builtin.scene.geometries",
           geometries.data(), geometries.size() * sizeof(R5GpuGeometryRecord), 0, false);
    append(frame_segments, frame_capacity, "builtin.scene.materials",
           materials.data(), materials.size() * sizeof(R5GpuMaterialRecord), 0, false);
    const void* light_data = gameplay_scene_.lights.empty() ?
        static_cast<const void*>(neutral_light.data()) :
        static_cast<const void*>(gameplay_scene_.lights.data());
    const std::size_t light_bytes = gameplay_scene_.lights.empty() ?
        neutral_light.size() :
        gameplay_scene_.lights.size() * sizeof(R5GpuLightRecord);
    append(frame_segments, frame_capacity, "builtin.scene.lights",
           light_data, light_bytes,
           static_cast<VkDeviceSize>(R5GameplayMaxLights) * sizeof(R5GpuLightRecord), false);
    static constexpr R5GpuLocalShadowRecord neutral_shadow;
    const bool no_projection = gameplay_scene_.local_shadows.empty();
    append(frame_segments, frame_capacity, "builtin.scene.localShadows",
           no_projection ? &neutral_shadow : gameplay_scene_.local_shadows.data(),
           (no_projection ? 1 : gameplay_scene_.local_shadows.size()) *
               sizeof(R5GpuLocalShadowRecord),
           static_cast<VkDeviceSize>(R5GameplayMaxLightViews) *
               sizeof(R5GpuLocalShadowRecord), false);
    append(frame_segments, frame_capacity, "builtin.scene.skins",
           neutral_skin.data(), neutral_skin.size(), 0, false);

    profile_begin = std::chrono::steady_clock::now();
    GameplayUploadFrame& upload = gameplay_uploads_[frame_index_];
    if (!ensure_gameplay_upload_capacity(upload, frame_capacity, diagnostics))
        return false;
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
        if (segment.data_size != 0)
            std::memcpy(destination, segment.data, segment.data_size);
        if (segment.size > segment.data_size)
            std::memset(destination + segment.data_size, 0,
                static_cast<std::size_t>(segment.size) - segment.data_size);
        if (!flush_segment(upload, segment))
            return false;
    }
    set_frame_profile_cpu(FrameProfileStage::SceneBufferCopy,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - profile_begin).count());
    profile_begin = std::chrono::steady_clock::now();
    upload.resources.clear();
    upload.resources.reserve(frame_segments.size());
    for (const Segment& segment : frame_segments)
        upload.resources.push_back({segment.source, upload.buffer, segment.offset, segment.size});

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

bool VulkanCore::validate_dynamic_indexed_draw(const DynamicIndexedDraw& draw) const noexcept
{
    if (!initialized_ || fatal_ || validation_failed_.load(std::memory_order_relaxed) ||
        !valid(xray::render::r5::validate_dynamic_indexed_draw(draw)) ||
        draw.pipeline.owner != resource_owner_ || draw.pipeline.slot > 1)
    {
        return false;
    }

    const WorldPipelineResource& pipeline = draw.pipeline.slot == 0 ?
        bootstrap_world_pipeline_ : bootstrap_sampled_opaque_pipeline_;
    const VertexLayout layout = { pipeline.vertex_stride,
        pipeline.attributes.data(), pipeline.attribute_count };
    if (!pipeline.occupied || pipeline.generation != draw.pipeline.generation ||
        pipeline.pipeline == VK_NULL_HANDLE || pipeline.render_pass != render_pass_ ||
        pipeline.main_pass != main_pass_compatibility() || pipeline.draw_kind != draw.draw_kind ||
        pipeline.topology != draw.topology || !complete_layout_equal(layout, draw.vertex_layout))
    {
        return false;
    }
    if (draw.draw_kind == WorldDrawKind::PositionColor)
        return draw.pipeline.slot == 0;
    if (draw.pipeline.slot != 1 || !valid_handle_value(draw.material) ||
        draw.material.owner != resource_owner_ || draw.material.slot >= sampled_opaque_materials_.size())
    {
        return false;
    }
    const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[draw.material.slot];
    if (!material.occupied || material.generation != draw.material.generation ||
        material.retain_count == 0 ||
        material.descriptor_set == VK_NULL_HANDLE ||
        !valid_handle_value(material.texture) ||
        material.texture.owner != resource_owner_ ||
        material.texture.slot >= textures_.size()) {
      return false;
    }
    const TextureResource& texture = textures_[material.texture.slot];
    return texture.occupied && texture.generation == material.texture.generation &&
        texture.image != VK_NULL_HANDLE && texture.view != VK_NULL_HANDLE &&
        texture.descriptor_set == material.descriptor_set && texture.material_ref_count != 0 &&
        texture.info.array_layers == 1 && !texture.info.cube;
}

bool VulkanCore::record_dynamic_indexed_draw(const DynamicIndexedDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || !forward_subpass_active_ || image_index_ >= command_buffers_.size() ||
        !validate_dynamic_indexed_draw(draw))
    {
        emit(DiagnosticSeverity::Error, "record_dynamic_indexed_draw", VK_ERROR_INITIALIZATION_FAILED,
            "R5 dynamic indexed draw packet or world-pipeline ownership is invalid, stale, or incompatible");
        return false;
    }

    const VkDeviceSize vertex_size = draw.vertex_bytes.size;
    const VkDeviceSize index_size = draw.index_count * sizeof(std::uint32_t);
    DynamicUploadChunk* chunk = nullptr;
    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    if (!allocate_dynamic_upload(vertex_size, index_size, chunk, vertex_offset, index_offset))
        return false;
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + vertex_offset, draw.vertex_bytes.data,
        static_cast<std::size_t>(vertex_size));
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + index_offset, draw.indices,
        static_cast<std::size_t>(index_size));
    if (!flush_dynamic_upload(*chunk, vertex_offset, index_offset + index_size - vertex_offset))
        return false;

    const WorldPipelineResource& pipeline = draw.pipeline.slot == 0 ?
        bootstrap_world_pipeline_ : bootstrap_sampled_opaque_pipeline_;
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkRect2D full_scissor = {
        .offset = {
            .x = 0,
            .y = 0},
                                   .extent = swapchain_extent_};
    if (!set_render_domain(draw.domain))
        return false;
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline.pipeline);
    vkCmdSetScissor(command, 0, 1, &full_scissor);
    if (draw.draw_kind == WorldDrawKind::SampledOpaque)
    {
        const SampledOpaqueMaterialResource& material = sampled_opaque_materials_[draw.material.slot];
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout_, 0, 1,
            &material.descriptor_set, 0, nullptr);
    }
    vkCmdBindVertexBuffers(command, 0, 1, &chunk->buffer, &vertex_offset);
    vkCmdBindIndexBuffer(command, chunk->buffer, index_offset, VK_INDEX_TYPE_UINT32);
    vkCmdPushConstants(command, pipeline_layout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
        sizeof(Matrix4x4), draw.mvp.elements);
    vkCmdDrawIndexed(command, static_cast<std::uint32_t>(draw.index_count), 1, 0, 0, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_deferred_static_lmh_draw(const DeferredStaticLmhDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        !valid_handle_value(draw.mesh) || draw.mesh.owner != resource_owner_ ||
        draw.mesh.slot >= meshes_.size() ||
        !valid_handle_value(draw.material) || draw.material.owner != resource_owner_ ||
        draw.material.slot >= sampled_opaque_materials_.size() ||
        !validate_geometry_slice(draw.mesh, draw.slice) ||
        deferred_transform_mapped_ == nullptr)
        return false;

    const MeshResource& mesh = meshes_[draw.mesh.slot];
    const VertexLayout mesh_layout = { mesh.vertex_stride, mesh.attributes.data(),
        mesh.attribute_count };
    if (!complete_layout_equal(mesh_layout, vertex_deferred_static_lmh_layout()))
        return false;
    const SampledOpaqueMaterialResource& material =
        sampled_opaque_materials_[draw.material.slot];
    if (!material.occupied || material.generation != draw.material.generation ||
        material.retain_count == 0 ||
        material.deferred_descriptor_set == VK_NULL_HANDLE)
        return false;
    const bool lightmapped = valid_handle_value(material.lightmap);
    const WorldPipelineResource& deferred_pipeline =
        material.recipe == R4MaterialRecipe::Terrain ?
            deferred_static_terrain_flat_pipeline_ :
            (material.recipe == R4MaterialRecipe::AlphaTest ?
                (lightmapped ? deferred_static_lmh_aref_flat_pipeline_ :
                               deferred_static_aref_flat_pipeline_) :
                (lightmapped ? deferred_static_lmh_flat_pipeline_ :
                               deferred_static_flat_pipeline_));
    if (!deferred_pipeline.occupied || deferred_pipeline.pipeline == VK_NULL_HANDLE)
        return false;

    if (deferred_transform_counts_[frame_index_] >= DeferredTransformsPerFrame)
    {
        emit(DiagnosticSeverity::Error, "record deferred static draw",
            VK_ERROR_OUT_OF_DEVICE_MEMORY,
            "Per-frame deferred transform capacity exhausted");
        return false;
    }
    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) * DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset = deferred_transform_stride_ * transform_index;
    DeferredStaticTransformBlock transforms = draw.transforms;
    if (material.recipe == R4MaterialRecipe::Terrain)
    {
        transforms.detail_parameters[0] = material.surface_textures.detail_scale;
        transforms.detail_parameters[1] = material.surface_textures.detail_scale;
    }
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) + transform_offset,
        &transforms, sizeof(transforms));
    if (!(deferred_transform_memory_properties_ & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
      if (!check(memory_allocator_.flush(deferred_transform_memory_),
                 "vmaFlushAllocation(deferred transforms)"))
        return false;
    }

    VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
    if (mesh.index_format == IndexFormat::Uint16)
        index_type = VK_INDEX_TYPE_UINT16;
    else if (mesh.index_format == IndexFormat::Uint32)
        index_type = VK_INDEX_TYPE_UINT32;
    else
        return false;

    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkDeviceSize vertex_offset = 0;
    const std::array<std::uint32_t, 3> dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(
            tree_static_globals_stride_ * frame_index_),
        0,
    }};
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_pipeline.pipeline);
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f};
    const VkRect2D scissor = {
        .offset = {
            .x = 0,
            .y = 0},
                              .extent = swapchain_extent_};
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_static_pipeline_layout_, 0, 1,
        &material.deferred_descriptor_set,
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    vkCmdBindVertexBuffers(command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
    vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
    vkCmdDrawIndexed(command, draw.slice.index_count, 1, draw.slice.first_index,
        static_cast<std::int32_t>(draw.slice.first_vertex), 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_deferred_dynamic_draw(
    const DeferredDynamicDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        draw.vertices == nullptr || draw.vertex_count == 0 ||
        draw.indices == nullptr || draw.index_count == 0 ||
        draw.vertex_count > std::numeric_limits<std::uint32_t>::max() ||
        draw.index_count > std::numeric_limits<std::uint32_t>::max() ||
        !std::all_of(draw.indices, draw.indices + draw.index_count,
            [&](std::uint32_t index) { return index < draw.vertex_count; }) ||
        !valid_handle_value(draw.material) ||
        draw.material.owner != resource_owner_ ||
        draw.material.slot >= sampled_opaque_materials_.size() ||
        deferred_transform_mapped_ == nullptr)
    {
        return false;
    }

    const SampledOpaqueMaterialResource& material =
        sampled_opaque_materials_[draw.material.slot];
    if (!material.occupied ||
        material.generation != draw.material.generation ||
        material.retain_count == 0 ||
        material.deferred_descriptor_set == VK_NULL_HANDLE)
    {
        return false;
    }
    const WorldPipelineResource* pipeline = nullptr;
    if (material.recipe == R4MaterialRecipe::Opaque)
        pipeline = &deferred_model_flat_pipeline_;
    else if (material.recipe == R4MaterialRecipe::AlphaTest)
        pipeline = &deferred_model_aref_flat_pipeline_;
    else
        return false;
    if (!pipeline->occupied || pipeline->pipeline == VK_NULL_HANDLE ||
        deferred_transform_counts_[frame_index_] >= DeferredTransformsPerFrame)
    {
        return false;
    }

    const VkDeviceSize vertex_size =
        static_cast<VkDeviceSize>(draw.vertex_count) * sizeof(VertexDeferredModel);
    const VkDeviceSize index_size =
        static_cast<VkDeviceSize>(draw.index_count) * sizeof(std::uint32_t);
    DynamicUploadChunk* chunk = nullptr;
    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    if (!allocate_dynamic_upload(
            vertex_size, index_size, chunk, vertex_offset, index_offset))
    {
        return false;
    }
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + vertex_offset,
        draw.vertices, static_cast<std::size_t>(vertex_size));
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + index_offset,
        draw.indices, static_cast<std::size_t>(index_size));
    if (!flush_dynamic_upload(
            *chunk, vertex_offset, index_offset + index_size - vertex_offset))
    {
        return false;
    }

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) * DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    if (!(deferred_transform_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(deferred_transform_memory_),
                "vmaFlushAllocation(deferred dynamic transforms)"))
        {
            return false;
        }
    }

    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f};
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_};
    const std::array<std::uint32_t, 3> dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(
            tree_static_globals_stride_ * frame_index_),
        0,
    }};
    vkCmdBindPipeline(
        command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->pipeline);
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_static_pipeline_layout_, 0, 1,
        &material.deferred_descriptor_set,
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    vkCmdBindVertexBuffers(command, 0, 1, &chunk->buffer, &vertex_offset);
    vkCmdBindIndexBuffer(
        command, chunk->buffer, index_offset, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(command,
        static_cast<std::uint32_t>(draw.index_count), 1, 0, 0, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_tree_draw(const TreeDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        !valid_handle_value(draw.mesh) ||
        draw.mesh.owner != resource_owner_ ||
        draw.mesh.slot >= meshes_.size() ||
        !valid_handle_value(draw.material) ||
        draw.material.owner != resource_owner_ ||
        draw.material.slot >= sampled_opaque_materials_.size() ||
        !validate_geometry_slice(draw.mesh, draw.slice) ||
        deferred_transform_mapped_ == nullptr ||
        tree_static_globals_mapped_ == nullptr ||
        tree_constants_mapped_ == nullptr)
    {
        return false;
    }

    const MeshResource& mesh = meshes_[draw.mesh.slot];
    const VertexLayout mesh_layout = {
        mesh.vertex_stride, mesh.attributes.data(), mesh.attribute_count};
    if (!complete_layout_equal(mesh_layout, vertex_tree_layout()))
        return false;
    const SampledOpaqueMaterialResource& material =
        sampled_opaque_materials_[draw.material.slot];
    if (!material.occupied ||
        material.generation != draw.material.generation ||
        material.retain_count == 0 ||
        material.deferred_descriptor_set == VK_NULL_HANDLE)
    {
        return false;
    }
    const WorldPipelineResource* pipeline = nullptr;
    switch (material.recipe)
    {
    case R4MaterialRecipe::TreeWind:
        pipeline = &deferred_tree_wind_flat_pipeline_;
        break;
    case R4MaterialRecipe::TreeStatic:
        pipeline = &deferred_tree_static_flat_pipeline_;
        break;
    case R4MaterialRecipe::TreeWindBlend:
        pipeline = &deferred_tree_wind_blend_flat_pipeline_;
        break;
    case R4MaterialRecipe::TreeStaticBlend:
        pipeline = &deferred_tree_static_blend_flat_pipeline_;
        break;
    default:
        return false;
    }
    if (!pipeline->occupied || pipeline->pipeline == VK_NULL_HANDLE ||
        deferred_transform_counts_[frame_index_] >=
            DeferredTransformsPerFrame ||
        tree_constant_counts_[frame_index_] >= TreeConstantsPerFrame)
    {
        return false;
    }

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) *
            DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    const VkDeviceSize constants_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize constants_offset =
        tree_constants_stride_ * constants_index;
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &draw.static_globals, sizeof(draw.static_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            constants_offset,
        &draw.constants, sizeof(draw.constants));

    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(deferred_transform_memory_,
            deferred_transform_memory_properties_,
            "vmaFlushAllocation(tree transforms)") ||
        !flush_memory(tree_static_globals_memory_,
            tree_static_globals_memory_properties_,
            "vmaFlushAllocation(tree static globals)") ||
        !flush_memory(tree_constants_memory_,
            tree_constants_memory_properties_,
            "vmaFlushAllocation(tree constants)"))
    {
        return false;
    }

    VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
    if (mesh.index_format == IndexFormat::Uint16)
        index_type = VK_INDEX_TYPE_UINT16;
    else if (mesh.index_format == IndexFormat::Uint32)
        index_type = VK_INDEX_TYPE_UINT32;
    else
        return false;
    const std::array<std::uint32_t, 3> dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(constants_offset),
    }};
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkDeviceSize vertex_offset = 0;
    vkCmdBindPipeline(
        command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->pipeline);
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_static_pipeline_layout_, 0, 1,
        &material.deferred_descriptor_set,
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    vkCmdBindVertexBuffers(
        command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
    vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
    vkCmdDrawIndexed(command, draw.slice.index_count, 1,
        draw.slice.first_index,
        static_cast<std::int32_t>(draw.slice.first_vertex), 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_lod_draw(const LodDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        !valid_handle_value(draw.material) ||
        draw.material.owner != resource_owner_ ||
        draw.material.slot >= sampled_opaque_materials_.size() ||
        !deferred_lod_pipeline_.occupied ||
        deferred_lod_pipeline_.pipeline == VK_NULL_HANDLE ||
        tree_static_globals_mapped_ == nullptr)
    {
        return false;
    }

    const SampledOpaqueMaterialResource& material =
        sampled_opaque_materials_[draw.material.slot];
    if (!material.occupied ||
        material.generation != draw.material.generation ||
        material.retain_count == 0 ||
        material.deferred_descriptor_set == VK_NULL_HANDLE)
    {
        return false;
    }

    static constexpr std::array<std::uint32_t, 6> indices = {
        0, 1, 2, 3, 2, 1};
    DynamicUploadChunk* chunk = nullptr;
    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    if (!allocate_dynamic_upload(sizeof(draw.vertices), sizeof(indices),
            chunk, vertex_offset, index_offset))
    {
        return false;
    }
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + vertex_offset,
        draw.vertices.data(), sizeof(draw.vertices));
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + index_offset,
        indices.data(), sizeof(indices));
    if (!flush_dynamic_upload(*chunk, vertex_offset,
            index_offset + sizeof(indices) - vertex_offset))
    {
        return false;
    }

    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &draw.static_globals, sizeof(draw.static_globals));
    if (!(tree_static_globals_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(tree_static_globals_memory_),
                "vmaFlushAllocation(LOD static globals)"))
        {
            return false;
        }
    }

    const std::array<std::uint32_t, 3> dynamic_offsets = {{
        0,
        static_cast<std::uint32_t>(static_globals_offset),
        0,
    }};
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_lod_pipeline_.pipeline);
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        deferred_static_pipeline_layout_, 0, 1,
        &material.deferred_descriptor_set,
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    vkCmdBindVertexBuffers(command, 0, 1, &chunk->buffer, &vertex_offset);
    vkCmdBindIndexBuffer(
        command, chunk->buffer, index_offset, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(command, static_cast<std::uint32_t>(indices.size()),
        1, 0, 0, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::begin_lighting_subpass() noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size())
    {
        return false;
    }
    vkCmdNextSubpass(
        command_buffers_[image_index_], VK_SUBPASS_CONTENTS_INLINE);
    lighting_subpass_active_ = true;
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::render_spot_shadow(
    const SpotShadowPass& pass) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return true;
    if (!frame_acquired_ || lighting_subpass_active_ ||
        forward_subpass_active_ || pass.light_count == 0 ||
        pass.light_count > SpotShadowLightsPerFrame ||
        pass.page_count == 0 || pass.lights == nullptr ||
        (pass.model_caster_count != 0 &&
            pass.model_casters == nullptr) ||
        (pass.static_caster_count != 0 &&
            pass.static_casters == nullptr) ||
        (pass.tree_caster_count != 0 &&
            pass.tree_casters == nullptr) ||
        image_index_ >= emissive_descriptor_sets_.size() ||
        emissive_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        frame_index_ >= spot_shadow_command_buffers_.size() ||
        spot_shadow_command_buffers_[frame_index_] == VK_NULL_HANDLE ||
        spot_shadow_fences_[frame_index_] == VK_NULL_HANDLE ||
        spot_shadow_pipeline_ == VK_NULL_HANDLE ||
        spot_shadow_model_aref_pipeline_ == VK_NULL_HANDLE ||
        spot_shadow_static_pipeline_ == VK_NULL_HANDLE ||
        spot_shadow_static_aref_pipeline_ == VK_NULL_HANDLE ||
        (pass.tree_caster_count != 0 &&
            std::any_of(spot_shadow_tree_pipelines_.begin(),
                spot_shadow_tree_pipelines_.end(),
                [](VkPipeline pipeline) {
                    return pipeline == VK_NULL_HANDLE;
                })) ||
        deferred_transform_mapped_ == nullptr ||
        (pass.tree_caster_count != 0 &&
            tree_static_globals_mapped_ == nullptr))
    {
        return false;
    }
    std::size_t alpha_tested_model_casters = 0;
    std::size_t alpha_tested_static_casters = 0;
    for (std::size_t index = 0; index < pass.light_count; ++index)
    {
        const SpotShadowLightDraw& light = pass.lights[index];
        if (light.page >= pass.page_count ||
            light.tile_size <= 4 ||
            light.tile_x + light.tile_size > LocalShadowMapExtent ||
            light.tile_y + light.tile_size > LocalShadowMapExtent ||
            light.model_caster_first > pass.model_caster_count ||
            light.model_caster_count >
                pass.model_caster_count -
                    light.model_caster_first ||
            light.static_caster_first >
                pass.static_caster_count ||
            light.static_caster_count >
                pass.static_caster_count -
                    light.static_caster_first ||
            light.tree_caster_first >
                pass.tree_caster_count ||
            light.tree_caster_count >
                pass.tree_caster_count -
                    light.tree_caster_first ||
            (light.model_caster_count == 0 &&
                light.static_caster_count == 0 &&
                light.tree_caster_count == 0))
        {
            return false;
        }
        for (std::size_t caster_index = light.static_caster_first;
             caster_index < light.static_caster_first +
                 light.static_caster_count; ++caster_index)
        {
            const ShadowStaticDraw& caster =
                pass.static_casters[caster_index];
            if (!valid_handle_value(caster.material) ||
                caster.material.owner != resource_owner_ ||
                caster.material.slot >=
                    sampled_opaque_materials_.size())
            {
                return false;
            }
            const SampledOpaqueMaterialResource& material =
                sampled_opaque_materials_[caster.material.slot];
            if (material.occupied &&
                material.generation == caster.material.generation &&
                material.recipe == R4MaterialRecipe::AlphaTest)
            {
                ++alpha_tested_static_casters;
            }
        }
        for (std::size_t caster_index = light.model_caster_first;
             caster_index < light.model_caster_first +
                 light.model_caster_count; ++caster_index)
        {
            const ShadowModelDraw& caster =
                pass.model_casters[caster_index];
            if (!valid_handle_value(caster.material) ||
                caster.material.owner != resource_owner_ ||
                caster.material.slot >=
                    sampled_opaque_materials_.size())
            {
                return false;
            }
            const SampledOpaqueMaterialResource& material =
                sampled_opaque_materials_[caster.material.slot];
            if (!material.occupied ||
                material.generation != caster.material.generation ||
                material.retain_count == 0 ||
                (material.recipe != R4MaterialRecipe::Opaque &&
                    material.recipe != R4MaterialRecipe::AlphaTest))
            {
                return false;
            }
            if (material.recipe == R4MaterialRecipe::AlphaTest)
                ++alpha_tested_model_casters;
        }
    }
    if (!ensure_spot_shadow_pages(pass.page_count) ||
        spot_shadow_pages_.size() < pass.page_count ||
        shadowed_spot_descriptor_sets_.size() <
            spot_shadow_pages_.size() * images_.size())
    {
        return false;
    }
    if (!spot_shadow_query_reported_)
    {
        emit(DiagnosticSeverity::Info, "local shadow", VK_SUCCESS,
            "R4 shadow atlas scheduled %zu alpha-tested model, %zu alpha-tested static and %zu tree caster draws",
            alpha_tested_model_casters,
            alpha_tested_static_casters, pass.tree_caster_count);
    }

    VkFence& fence = spot_shadow_fences_[frame_index_];
    if (spot_shadow_submission_pending_[frame_index_])
    {
        if (!check(vkWaitForFences(device_, 1, &fence, VK_TRUE,
                std::numeric_limits<std::uint64_t>::max()),
                "vkWaitForFences(R4 shadow atlas)"))
        {
            return false;
        }
        spot_shadow_submission_pending_[frame_index_] = false;
        const auto& previous_casters =
            spot_shadow_query_casters_[frame_index_];
        bool all_pages_nonzero = !previous_casters.empty();
        for (std::size_t page_index = 0;
             page_index < previous_casters.size(); ++page_index)
        {
            std::uint64_t passed_samples = 0;
            const VkResult query_result = vkGetQueryPoolResults(
                device_,
                spot_shadow_pages_[page_index].query_pool,
                frame_index_, 1, sizeof(passed_samples),
                &passed_samples, sizeof(passed_samples),
                VK_QUERY_RESULT_64_BIT |
                    VK_QUERY_RESULT_WAIT_BIT);
            if (!check(query_result,
                    "vkGetQueryPoolResults(R4 shadow atlas page)"))
            {
                return false;
            }
            all_pages_nonzero =
                all_pages_nonzero && passed_samples != 0;
            if (!spot_shadow_query_reported_)
            {
                emit(DiagnosticSeverity::Info, "local shadow",
                    VK_SUCCESS,
                    "R4 shadow atlas page %zu wrote %llu depth samples from %zu casters",
                    page_index,
                    static_cast<unsigned long long>(
                        passed_samples),
                    previous_casters[page_index]);
            }
        }
        if (!spot_shadow_query_reported_)
        {
            emit(all_pages_nonzero ? DiagnosticSeverity::Info :
                    DiagnosticSeverity::Warning,
                "local shadow", VK_SUCCESS,
                "R4 shadow atlas validation: pages=%zu all_nonzero=%u",
                previous_casters.size(),
                all_pages_nonzero ? 1u : 0u);
            spot_shadow_query_reported_ = true;
        }
        spot_shadow_query_casters_[frame_index_].clear();
    }

    const VkCommandBuffer command =
        spot_shadow_command_buffers_[frame_index_];
    if (!check(vkResetCommandBuffer(command, 0),
            "vkResetCommandBuffer(R4 shadow atlas)"))
    {
        return false;
    }
    const VkCommandBufferBeginInfo begin_info = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (!check(vkBeginCommandBuffer(command, &begin_info),
            "vkBeginCommandBuffer(R4 shadow atlas)"))
    {
        return false;
    }
    const auto record_model = [&](const ShadowModelDraw& caster,
                                  std::uint32_t static_globals_offset) {
        if (caster.vertices == nullptr ||
            caster.vertex_count == 0 ||
            caster.indices == nullptr ||
            caster.index_count == 0 ||
            caster.vertex_count >
                std::numeric_limits<std::uint32_t>::max() ||
            caster.index_count >
                std::numeric_limits<std::uint32_t>::max() ||
            !valid_handle_value(caster.material) ||
            caster.material.owner != resource_owner_ ||
            caster.material.slot >= sampled_opaque_materials_.size() ||
            deferred_transform_counts_[frame_index_] >=
                DeferredTransformsPerFrame)
        {
            return false;
        }
        const SampledOpaqueMaterialResource& material =
            sampled_opaque_materials_[caster.material.slot];
        if (!material.occupied ||
            material.generation != caster.material.generation ||
            material.retain_count == 0 ||
            (material.recipe != R4MaterialRecipe::Opaque &&
                material.recipe != R4MaterialRecipe::AlphaTest))
        {
            return false;
        }
        const bool alpha_test =
            material.recipe == R4MaterialRecipe::AlphaTest;
        const VkDeviceSize vertex_size =
            static_cast<VkDeviceSize>(caster.vertex_count) *
            sizeof(VertexDeferredModel);
        const VkDeviceSize index_size =
            static_cast<VkDeviceSize>(caster.index_count) *
            sizeof(std::uint32_t);
        DynamicUploadChunk* chunk = nullptr;
        VkDeviceSize vertex_offset = 0;
        VkDeviceSize index_offset = 0;
        if (!allocate_dynamic_upload(vertex_size, index_size,
                chunk, vertex_offset, index_offset))
        {
            return false;
        }
        std::memcpy(
            static_cast<std::byte*>(chunk->mapped) +
                vertex_offset,
            caster.vertices, static_cast<std::size_t>(vertex_size));
        std::memcpy(
            static_cast<std::byte*>(chunk->mapped) +
                index_offset,
            caster.indices, static_cast<std::size_t>(index_size));
        if (!flush_dynamic_upload(*chunk, vertex_offset,
                index_offset + index_size - vertex_offset))
        {
            return false;
        }
        const VkDeviceSize transform_index =
            static_cast<VkDeviceSize>(frame_index_) *
                DeferredTransformsPerFrame +
            deferred_transform_counts_[frame_index_]++;
        const VkDeviceSize transform_offset =
            deferred_transform_stride_ * transform_index;
        if (transform_offset >
            std::numeric_limits<std::uint32_t>::max())
        {
            return false;
        }
        std::memcpy(
            static_cast<std::byte*>(deferred_transform_mapped_) +
                transform_offset,
            &caster.transforms, sizeof(caster.transforms));
        if (alpha_test)
        {
            if (material.deferred_descriptor_set == VK_NULL_HANDLE)
                return false;
            const std::array<std::uint32_t, 3> offsets = {{
                static_cast<std::uint32_t>(transform_offset),
                static_globals_offset, 0,
            }};
            vkCmdBindPipeline(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                spot_shadow_model_aref_pipeline_);
            vkCmdBindDescriptorSets(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                deferred_static_pipeline_layout_, 0, 1,
                &material.deferred_descriptor_set,
                static_cast<std::uint32_t>(offsets.size()),
                offsets.data());
        }
        else
        {
            const std::array<std::uint32_t, 2> offsets = {{
                0, static_cast<std::uint32_t>(
                    transform_offset)}};
            vkCmdBindPipeline(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                spot_shadow_pipeline_);
            vkCmdBindDescriptorSets(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                emissive_pipeline_layout_, 0, 1,
                &emissive_descriptor_sets_[image_index_],
                static_cast<std::uint32_t>(offsets.size()),
                offsets.data());
        }
        vkCmdBindVertexBuffers(
            command, 0, 1, &chunk->buffer, &vertex_offset);
        vkCmdBindIndexBuffer(command, chunk->buffer,
            index_offset, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(command,
            static_cast<std::uint32_t>(caster.index_count),
            1, 0, 0, 0);
        return true;
    };
    const auto record_static = [&](const ShadowStaticDraw& caster) {
        if (!valid_handle_value(caster.mesh) ||
            caster.mesh.owner != resource_owner_ ||
            caster.mesh.slot >= meshes_.size() ||
            !valid_handle_value(caster.material) ||
            caster.material.owner != resource_owner_ ||
            caster.material.slot >= sampled_opaque_materials_.size() ||
            !validate_geometry_slice(caster.mesh, caster.slice) ||
            deferred_transform_counts_[frame_index_] >=
                DeferredTransformsPerFrame)
        {
            return false;
        }
        const MeshResource& mesh = meshes_[caster.mesh.slot];
        const VertexLayout mesh_layout = {
            mesh.vertex_stride, mesh.attributes.data(),
            mesh.attribute_count};
        if (!complete_layout_equal(mesh_layout,
                vertex_deferred_static_lmh_layout()))
        {
            return false;
        }
        const SampledOpaqueMaterialResource& material =
            sampled_opaque_materials_[caster.material.slot];
        if (!material.occupied ||
            material.generation != caster.material.generation ||
            material.retain_count == 0 ||
            material.deferred_descriptor_set == VK_NULL_HANDLE ||
            (material.recipe != R4MaterialRecipe::Opaque &&
                material.recipe != R4MaterialRecipe::AlphaTest &&
                material.recipe != R4MaterialRecipe::Terrain))
        {
            return false;
        }
        const bool alpha_test =
            material.recipe == R4MaterialRecipe::AlphaTest;
        VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
        if (mesh.index_format == IndexFormat::Uint16)
            index_type = VK_INDEX_TYPE_UINT16;
        else if (mesh.index_format == IndexFormat::Uint32)
            index_type = VK_INDEX_TYPE_UINT32;
        else
            return false;
        const VkDeviceSize transform_index =
            static_cast<VkDeviceSize>(frame_index_) *
                DeferredTransformsPerFrame +
            deferred_transform_counts_[frame_index_]++;
        const VkDeviceSize transform_offset =
            deferred_transform_stride_ * transform_index;
        if (transform_offset >
            std::numeric_limits<std::uint32_t>::max())
        {
            return false;
        }
        std::memcpy(
            static_cast<std::byte*>(deferred_transform_mapped_) +
                transform_offset,
            &caster.transforms, sizeof(caster.transforms));
        if (alpha_test)
        {
            const std::array<std::uint32_t, 3> offsets = {{
                static_cast<std::uint32_t>(transform_offset),
                static_cast<std::uint32_t>(
                    tree_static_globals_stride_ * frame_index_),
                0,
            }};
            vkCmdBindPipeline(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                spot_shadow_static_aref_pipeline_);
            vkCmdBindDescriptorSets(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                deferred_static_pipeline_layout_, 0, 1,
                &material.deferred_descriptor_set,
                static_cast<std::uint32_t>(offsets.size()),
                offsets.data());
        }
        else
        {
            const std::array<std::uint32_t, 2> offsets = {{
                0, static_cast<std::uint32_t>(transform_offset)}};
            vkCmdBindPipeline(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                spot_shadow_static_pipeline_);
            vkCmdBindDescriptorSets(command,
                VK_PIPELINE_BIND_POINT_GRAPHICS,
                emissive_pipeline_layout_, 0, 1,
                &emissive_descriptor_sets_[image_index_],
                static_cast<std::uint32_t>(offsets.size()),
                offsets.data());
        }
        constexpr VkDeviceSize vertex_offset = 0;
        vkCmdBindVertexBuffers(command, 0, 1,
            &mesh.vertex_buffer, &vertex_offset);
        vkCmdBindIndexBuffer(command, mesh.index_buffer,
            0, index_type);
        vkCmdDrawIndexed(command, caster.slice.index_count, 1,
            caster.slice.first_index,
            static_cast<std::int32_t>(
                caster.slice.first_vertex), 0);
        return true;
    };
    const auto record_tree = [&](const ShadowTreeDraw& caster,
                                 std::uint32_t static_globals_offset) {
        if (!valid_handle_value(caster.mesh) ||
            caster.mesh.owner != resource_owner_ ||
            caster.mesh.slot >= meshes_.size() ||
            !valid_handle_value(caster.material) ||
            caster.material.owner != resource_owner_ ||
            caster.material.slot >= sampled_opaque_materials_.size() ||
            !validate_geometry_slice(caster.mesh, caster.slice) ||
            deferred_transform_counts_[frame_index_] >=
                DeferredTransformsPerFrame ||
            tree_constant_counts_[frame_index_] >=
                TreeConstantsPerFrame)
        {
            return false;
        }
        const MeshResource& mesh = meshes_[caster.mesh.slot];
        const VertexLayout mesh_layout = {
            mesh.vertex_stride, mesh.attributes.data(),
            mesh.attribute_count};
        if (!complete_layout_equal(mesh_layout, vertex_tree_layout()))
            return false;
        const SampledOpaqueMaterialResource& material =
            sampled_opaque_materials_[caster.material.slot];
        if (!material.occupied ||
            material.generation != caster.material.generation ||
            material.retain_count == 0 ||
            material.deferred_descriptor_set == VK_NULL_HANDLE)
        {
            return false;
        }
        std::size_t pipeline_index = 0;
        switch (material.recipe)
        {
        case R4MaterialRecipe::TreeWind:
            pipeline_index = 0;
            break;
        case R4MaterialRecipe::TreeStatic:
            pipeline_index = 1;
            break;
        case R4MaterialRecipe::TreeWindBlend:
            pipeline_index = 2;
            break;
        case R4MaterialRecipe::TreeStaticBlend:
            pipeline_index = 3;
            break;
        default:
            return false;
        }
        VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
        if (mesh.index_format == IndexFormat::Uint16)
            index_type = VK_INDEX_TYPE_UINT16;
        else if (mesh.index_format == IndexFormat::Uint32)
            index_type = VK_INDEX_TYPE_UINT32;
        else
            return false;
        const VkDeviceSize transform_index =
            static_cast<VkDeviceSize>(frame_index_) *
                DeferredTransformsPerFrame +
            deferred_transform_counts_[frame_index_]++;
        const VkDeviceSize transform_offset =
            deferred_transform_stride_ * transform_index;
        const VkDeviceSize constants_index =
            static_cast<VkDeviceSize>(frame_index_) *
                TreeConstantsPerFrame +
            tree_constant_counts_[frame_index_]++;
        const VkDeviceSize constants_offset =
            tree_constants_stride_ * constants_index;
        if (transform_offset >
                std::numeric_limits<std::uint32_t>::max() ||
            constants_offset >
                std::numeric_limits<std::uint32_t>::max())
        {
            return false;
        }
        std::memcpy(
            static_cast<std::byte*>(deferred_transform_mapped_) +
                transform_offset,
            &caster.transforms, sizeof(caster.transforms));
        std::memcpy(
            static_cast<std::byte*>(tree_constants_mapped_) +
                constants_offset,
            &caster.constants, sizeof(caster.constants));
        const std::array<std::uint32_t, 3> offsets = {{
            static_cast<std::uint32_t>(transform_offset),
            static_globals_offset,
            static_cast<std::uint32_t>(constants_offset),
        }};
        vkCmdBindPipeline(command,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            spot_shadow_tree_pipelines_[pipeline_index]);
        vkCmdBindDescriptorSets(command,
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            deferred_static_pipeline_layout_, 0, 1,
            &material.deferred_descriptor_set,
            static_cast<std::uint32_t>(offsets.size()),
            offsets.data());
        constexpr VkDeviceSize vertex_offset = 0;
        vkCmdBindVertexBuffers(command, 0, 1,
            &mesh.vertex_buffer, &vertex_offset);
        vkCmdBindIndexBuffer(command, mesh.index_buffer,
            0, index_type);
        vkCmdDrawIndexed(command, caster.slice.index_count, 1,
            caster.slice.first_index,
            static_cast<std::int32_t>(
                caster.slice.first_vertex), 0);
        return true;
    };

    auto& page_casters =
        spot_shadow_query_casters_[frame_index_];
    page_casters.assign(pass.page_count, 0);
    for (std::uint32_t page_index = 0;
         page_index < pass.page_count; ++page_index)
    {
        SpotShadowPageResource& page =
            spot_shadow_pages_[page_index];
        VkImageMemoryBarrier barrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = page.initialized ?
                VK_ACCESS_SHADER_READ_BIT : VkAccessFlags{0},
            .dstAccessMask =
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            .oldLayout = page.initialized ?
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL :
                VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout =
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = page.image,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
                .levelCount = 1, .layerCount = 1,
            },
        };
        vkCmdPipelineBarrier(command,
            page.initialized ?
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT :
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            0, 0, nullptr, 0, nullptr, 1, &barrier);
        const VkRenderingAttachmentInfo depth = {
            .sType =
                VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = page.view,
            .imageLayout =
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .clearValue = {
                .depthStencil = {1.f, 0},
            },
        };
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = {
                .offset = {0, 0},
                .extent = {
                    LocalShadowMapExtent,
                    LocalShadowMapExtent},
            },
            .layerCount = 1,
            .pDepthAttachment = &depth,
        };
        vkCmdResetQueryPool(
            command, page.query_pool, frame_index_, 1);
        vkCmdBeginRendering(command, &rendering);
        vkCmdBeginQuery(
            command, page.query_pool, frame_index_, 0);
        for (std::size_t light_index = 0;
             light_index < pass.light_count; ++light_index)
        {
            const SpotShadowLightDraw& light =
                pass.lights[light_index];
            if (light.page != page_index)
                continue;
            const VkViewport viewport = {
                static_cast<float>(light.tile_x),
                static_cast<float>(light.tile_y),
                static_cast<float>(light.tile_size),
                static_cast<float>(light.tile_size),
                0.f, 1.f,
            };
            const VkRect2D scissor = {
                {static_cast<std::int32_t>(light.tile_x),
                    static_cast<std::int32_t>(light.tile_y)},
                {light.tile_size, light.tile_size},
            };
            vkCmdSetViewport(command, 0, 1, &viewport);
            vkCmdSetScissor(command, 0, 1, &scissor);
            const VkDeviceSize static_globals_index =
                FramesInFlight +
                static_cast<VkDeviceSize>(frame_index_) *
                    SpotShadowLightsPerFrame +
                light_index;
            const VkDeviceSize static_globals_offset =
                tree_static_globals_stride_ * static_globals_index;
            if (static_globals_offset >
                std::numeric_limits<std::uint32_t>::max())
            {
                vkCmdEndQuery(command, page.query_pool,
                    frame_index_);
                vkCmdEndRendering(command);
                return false;
            }
            std::memcpy(
                static_cast<std::byte*>(
                    tree_static_globals_mapped_) +
                    static_globals_offset,
                &light.static_globals,
                sizeof(light.static_globals));
            for (std::size_t caster_index =
                    light.model_caster_first;
                 caster_index < light.model_caster_first +
                    light.model_caster_count; ++caster_index)
            {
                if (!record_model(
                        pass.model_casters[caster_index],
                        static_cast<std::uint32_t>(
                            static_globals_offset)))
                {
                    vkCmdEndQuery(command, page.query_pool,
                        frame_index_);
                    vkCmdEndRendering(command);
                    return false;
                }
            }
            for (std::size_t caster_index =
                    light.static_caster_first;
                 caster_index < light.static_caster_first +
                    light.static_caster_count; ++caster_index)
            {
                if (!record_static(
                        pass.static_casters[caster_index]))
                {
                    vkCmdEndQuery(command, page.query_pool,
                        frame_index_);
                    vkCmdEndRendering(command);
                    return false;
                }
            }
            for (std::size_t caster_index =
                    light.tree_caster_first;
                 caster_index < light.tree_caster_first +
                    light.tree_caster_count; ++caster_index)
            {
                if (!record_tree(
                        pass.tree_casters[caster_index],
                        static_cast<std::uint32_t>(
                            static_globals_offset)))
                {
                    vkCmdEndQuery(command, page.query_pool,
                        frame_index_);
                    vkCmdEndRendering(command);
                    return false;
                }
            }
            page_casters[page_index] +=
                light.model_caster_count +
                light.static_caster_count +
                light.tree_caster_count;
        }
        vkCmdEndQuery(command, page.query_pool, frame_index_);
        vkCmdEndRendering(command);
        barrier.srcAccessMask =
            VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout =
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        barrier.newLayout =
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(command,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            0, 0, nullptr, 0, nullptr, 1, &barrier);
        page.initialized = true;
    }
    if (!(deferred_transform_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(deferred_transform_memory_),
                "vmaFlushAllocation(R4 shadow atlas transforms)"))
        {
            return false;
        }
    }
    if (pass.tree_caster_count != 0 &&
        !(tree_static_globals_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(tree_static_globals_memory_),
                "vmaFlushAllocation(R4 tree shadow globals)"))
        {
            return false;
        }
    }
    if (pass.tree_caster_count != 0 &&
        !(tree_constants_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(tree_constants_memory_),
                "vmaFlushAllocation(R4 tree shadow constants)"))
        {
            return false;
        }
    }
    if (!check(vkEndCommandBuffer(command),
            "vkEndCommandBuffer(R4 shadow atlas)") ||
        !check(vkResetFences(device_, 1, &fence),
            "vkResetFences(R4 shadow atlas)"))
    {
        return false;
    }
    const VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &command,
    };
    {
        std::lock_guard queue_lock(graphics_queue_mutex_);
        if (!check(vkQueueSubmit(graphics_queue_, 1, &submit, fence),
                "vkQueueSubmit(R4 shadow atlas)"))
            return false;
    }
    spot_shadow_submission_pending_[frame_index_] = true;
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_emissive(const EmissiveDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    const std::size_t pipeline_index =
        static_cast<std::size_t>(draw.recipe);
    if (!frame_acquired_ || !lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        image_index_ >= emissive_descriptor_sets_.size() ||
        emissive_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        pipeline_index >= emissive_pipelines_.size() ||
        emissive_pipelines_[pipeline_index] == VK_NULL_HANDLE ||
        draw.vertices == nullptr || draw.vertex_count == 0 ||
        draw.indices == nullptr || draw.index_count == 0 ||
        draw.vertex_count > std::numeric_limits<std::uint32_t>::max() ||
        draw.index_count > std::numeric_limits<std::uint32_t>::max() ||
        deferred_transform_mapped_ == nullptr ||
        tree_constants_mapped_ == nullptr ||
        deferred_transform_counts_[frame_index_] >=
            DeferredTransformsPerFrame ||
        tree_constant_counts_[frame_index_] >= TreeConstantsPerFrame)
    {
        return false;
    }

    const VkDeviceSize vertex_size =
        static_cast<VkDeviceSize>(draw.vertex_count) *
        sizeof(VertexDeferredModel);
    const VkDeviceSize index_size =
        static_cast<VkDeviceSize>(draw.index_count) *
        sizeof(std::uint32_t);
    DynamicUploadChunk* chunk = nullptr;
    VkDeviceSize vertex_offset = 0;
    VkDeviceSize index_offset = 0;
    if (!allocate_dynamic_upload(vertex_size, index_size, chunk,
            vertex_offset, index_offset))
        return false;
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + vertex_offset,
        draw.vertices, static_cast<std::size_t>(vertex_size));
    std::memcpy(static_cast<std::byte*>(chunk->mapped) + index_offset,
        draw.indices, static_cast<std::size_t>(index_size));
    if (!flush_dynamic_upload(*chunk, vertex_offset,
            index_offset + index_size - vertex_offset))
        return false;

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) *
            DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    const VkDeviceSize params_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize params_offset =
        tree_constants_stride_ * params_index;
    if (transform_offset > std::numeric_limits<std::uint32_t>::max() ||
        params_offset > std::numeric_limits<std::uint32_t>::max())
        return false;
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    EmissiveGlobalsBlock emissive_globals = {};
    std::copy(std::begin(draw.pda_params), std::end(draw.pda_params),
        std::begin(emissive_globals.pda_params));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            params_offset,
        &emissive_globals, sizeof(emissive_globals));
    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(deferred_transform_memory_,
            deferred_transform_memory_properties_,
            "vmaFlushAllocation(emissive transforms)") ||
        !flush_memory(tree_constants_memory_,
            tree_constants_memory_properties_,
            "vmaFlushAllocation(emissive params)"))
        return false;

    const VkCommandBuffer command = command_buffers_[image_index_];
    const float maximum_depth =
        draw.domain == RenderDomain::World ? 1.0f : 0.02f;
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = maximum_depth,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    const std::array<std::uint32_t, 2> dynamic_offsets = {{
        static_cast<std::uint32_t>(params_offset),
        static_cast<std::uint32_t>(transform_offset),
    }};
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        emissive_pipelines_[pipeline_index]);
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        emissive_pipeline_layout_, 0, 1,
        &emissive_descriptor_sets_[image_index_],
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    vkCmdBindVertexBuffers(
        command, 0, 1, &chunk->buffer, &vertex_offset);
    vkCmdBindIndexBuffer(
        command, chunk->buffer, index_offset, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(command,
        static_cast<std::uint32_t>(draw.index_count), 1, 0, 0, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_point_light(const PointLightDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || !lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        image_index_ >= point_light_descriptor_sets_.size() ||
        point_light_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        deferred_transform_mapped_ == nullptr ||
        tree_static_globals_mapped_ == nullptr ||
        tree_constants_mapped_ == nullptr ||
        dynamic_light_mapped_ == nullptr ||
        light_mask_back_pipeline_ == VK_NULL_HANDLE ||
        light_mask_front_pipeline_ == VK_NULL_HANDLE ||
        !valid_handle_value(draw.sphere) ||
        draw.sphere.owner != resource_owner_ ||
        draw.sphere.slot >= meshes_.size() ||
        !validate_geometry_slice(draw.sphere, draw.slice) ||
        deferred_transform_counts_[frame_index_] >=
            DeferredTransformsPerFrame ||
        tree_constant_counts_[frame_index_] >= TreeConstantsPerFrame ||
        light_constant_counts_[frame_index_] >= LightConstantsPerFrame)
    {
        return false;
    }
    const MeshResource& mesh = meshes_[draw.sphere.slot];
    const VertexLayout mesh_layout = {
        mesh.vertex_stride, mesh.attributes.data(), mesh.attribute_count};
    if (!complete_layout_equal(mesh_layout, vertex_position_color_layout()))
        return false;
    const VkPipeline pipeline =
        draw.reflected ? reflected_light_pipeline_ : point_light_pipeline_;
    if (pipeline == VK_NULL_HANDLE)
        return false;

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) *
            DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    const VkDeviceSize volume_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize volume_offset =
        tree_constants_stride_ * volume_index;
    const VkDeviceSize light_index =
        static_cast<VkDeviceSize>(frame_index_) * LightConstantsPerFrame +
        light_constant_counts_[frame_index_]++;
    const VkDeviceSize light_offset =
        dynamic_light_stride_ * light_index;
    if (transform_offset > std::numeric_limits<std::uint32_t>::max() ||
        static_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        volume_offset > std::numeric_limits<std::uint32_t>::max() ||
        light_offset > std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &draw.static_globals, sizeof(draw.static_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            volume_offset,
        &draw.volume_globals, sizeof(draw.volume_globals));
    std::memcpy(static_cast<std::byte*>(dynamic_light_mapped_) +
            light_offset,
        &draw.light, sizeof(draw.light));
    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(deferred_transform_memory_,
            deferred_transform_memory_properties_,
            "vmaFlushAllocation(light transforms)") ||
        !flush_memory(tree_static_globals_memory_,
            tree_static_globals_memory_properties_,
            "vmaFlushAllocation(light static globals)") ||
        !flush_memory(tree_constants_memory_,
            tree_constants_memory_properties_,
            "vmaFlushAllocation(light volume globals)") ||
        !flush_memory(dynamic_light_memory_,
            dynamic_light_memory_properties_,
            "vmaFlushAllocation(dynamic light)"))
    {
        return false;
    }

    VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
    if (mesh.index_format == IndexFormat::Uint16)
        index_type = VK_INDEX_TYPE_UINT16;
    else if (mesh.index_format == IndexFormat::Uint32)
        index_type = VK_INDEX_TYPE_UINT32;
    else
        return false;
    const std::array<std::uint32_t, 5> dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(light_offset),
        static_cast<std::uint32_t>(volume_offset),
        static_cast<std::uint32_t>(volume_offset),
    }};
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    const auto draw_light_volume = [&](VkPipeline pipeline,
                                       VkPipelineLayout layout,
                                       VkDescriptorSet descriptor_set) noexcept {
        vkCmdBindPipeline(
            command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
            layout, 0, 1, &descriptor_set,
            static_cast<std::uint32_t>(dynamic_offsets.size()),
            dynamic_offsets.data());
        constexpr VkDeviceSize vertex_offset = 0;
        vkCmdBindVertexBuffers(
            command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
        vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
        vkCmdDrawIndexed(command, draw.slice.index_count, 1,
            draw.slice.first_index,
            static_cast<std::int32_t>(draw.slice.first_vertex), 0);
    };
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    draw_light_volume(light_mask_back_pipeline_,
        point_light_pipeline_layout_,
        point_light_descriptor_sets_[image_index_]);
    draw_light_volume(light_mask_front_pipeline_,
        point_light_pipeline_layout_,
        point_light_descriptor_sets_[image_index_]);
    draw_light_volume(pipeline, point_light_pipeline_layout_,
        point_light_descriptor_sets_[image_index_]);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_spot_light(const SpotLightDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    const bool shadowed =
        draw.shadow_page !=
        std::numeric_limits<std::uint32_t>::max();
    const std::size_t shadow_descriptor_index = shadowed ?
        static_cast<std::size_t>(draw.shadow_page) *
            images_.size() + image_index_ : 0;
    if (!frame_acquired_ || !lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        image_index_ >= spot_light_descriptor_sets_.size() ||
        spot_light_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        (shadowed &&
            (draw.shadow_page >= spot_shadow_pages_.size() ||
                shadow_descriptor_index >=
                    shadowed_spot_descriptor_sets_.size() ||
                shadowed_spot_descriptor_sets_[
                    shadow_descriptor_index] ==
                    VK_NULL_HANDLE ||
                shadowed_spot_light_pipeline_ == VK_NULL_HANDLE)) ||
        image_index_ >= point_light_descriptor_sets_.size() ||
        point_light_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        (!shadowed && spot_light_pipeline_ == VK_NULL_HANDLE) ||
        light_mask_back_pipeline_ == VK_NULL_HANDLE ||
        light_mask_front_pipeline_ == VK_NULL_HANDLE ||
        deferred_transform_mapped_ == nullptr ||
        tree_static_globals_mapped_ == nullptr ||
        tree_constants_mapped_ == nullptr ||
        dynamic_light_mapped_ == nullptr ||
        !valid_handle_value(draw.cone) ||
        draw.cone.owner != resource_owner_ ||
        draw.cone.slot >= meshes_.size() ||
        !validate_geometry_slice(draw.cone, draw.slice) ||
        deferred_transform_counts_[frame_index_] >=
            DeferredTransformsPerFrame ||
        tree_constant_counts_[frame_index_] >
            TreeConstantsPerFrame - 2 ||
        light_constant_counts_[frame_index_] >= LightConstantsPerFrame)
    {
        return false;
    }
    const MeshResource& mesh = meshes_[draw.cone.slot];
    const VertexLayout mesh_layout = {
        mesh.vertex_stride, mesh.attributes.data(), mesh.attribute_count};
    if (!complete_layout_equal(
            mesh_layout, vertex_position_color_layout()))
        return false;

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) *
            DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    const VkDeviceSize volume_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize volume_offset =
        tree_constants_stride_ * volume_index;
    const VkDeviceSize spot_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize spot_offset =
        tree_constants_stride_ * spot_index;
    const VkDeviceSize light_index =
        static_cast<VkDeviceSize>(frame_index_) * LightConstantsPerFrame +
        light_constant_counts_[frame_index_]++;
    const VkDeviceSize light_offset =
        dynamic_light_stride_ * light_index;
    if (transform_offset > std::numeric_limits<std::uint32_t>::max() ||
        static_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        volume_offset > std::numeric_limits<std::uint32_t>::max() ||
        spot_offset > std::numeric_limits<std::uint32_t>::max() ||
        light_offset > std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }
    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &draw.static_globals, sizeof(draw.static_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            volume_offset,
        &draw.volume_globals, sizeof(draw.volume_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            spot_offset,
        &draw.spot_globals, sizeof(draw.spot_globals));
    std::memcpy(static_cast<std::byte*>(dynamic_light_mapped_) +
            light_offset,
        &draw.light, sizeof(draw.light));
    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(deferred_transform_memory_,
            deferred_transform_memory_properties_,
            "vmaFlushAllocation(spot transforms)") ||
        !flush_memory(tree_static_globals_memory_,
            tree_static_globals_memory_properties_,
            "vmaFlushAllocation(spot static globals)") ||
        !flush_memory(tree_constants_memory_,
            tree_constants_memory_properties_,
            "vmaFlushAllocation(spot globals)") ||
        !flush_memory(dynamic_light_memory_,
            dynamic_light_memory_properties_,
            "vmaFlushAllocation(spot dynamic light)"))
    {
        return false;
    }

    VkIndexType index_type = VK_INDEX_TYPE_MAX_ENUM;
    if (mesh.index_format == IndexFormat::Uint16)
        index_type = VK_INDEX_TYPE_UINT16;
    else if (mesh.index_format == IndexFormat::Uint32)
        index_type = VK_INDEX_TYPE_UINT32;
    else
        return false;
    const std::array<std::uint32_t, 5> dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(light_offset),
        static_cast<std::uint32_t>(spot_offset),
        static_cast<std::uint32_t>(volume_offset),
    }};
    const std::array<std::uint32_t, 5>
        shadowed_dynamic_offsets = {{
            static_cast<std::uint32_t>(static_globals_offset),
            static_cast<std::uint32_t>(light_offset),
            static_cast<std::uint32_t>(spot_offset),
            static_cast<std::uint32_t>(volume_offset),
            static_cast<std::uint32_t>(transform_offset),
        }};
    const std::array<std::uint32_t, 5> mask_dynamic_offsets = {{
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(light_offset),
        static_cast<std::uint32_t>(volume_offset),
        static_cast<std::uint32_t>(volume_offset),
    }};
    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    const auto draw_mask = [&](VkPipeline pipeline) noexcept {
        vkCmdBindPipeline(
            command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
            point_light_pipeline_layout_, 0, 1,
            &point_light_descriptor_sets_[image_index_],
            static_cast<std::uint32_t>(mask_dynamic_offsets.size()),
            mask_dynamic_offsets.data());
        constexpr VkDeviceSize vertex_offset = 0;
        vkCmdBindVertexBuffers(
            command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
        vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
        vkCmdDrawIndexed(command, draw.slice.index_count, 1,
            draw.slice.first_index,
            static_cast<std::int32_t>(draw.slice.first_vertex), 0);
    };
    draw_mask(light_mask_back_pipeline_);
    draw_mask(light_mask_front_pipeline_);
    const VkPipeline light_pipeline = shadowed ?
        shadowed_spot_light_pipeline_ : spot_light_pipeline_;
    const VkPipelineLayout light_layout = shadowed ?
        shadowed_spot_pipeline_layout_ : spot_light_pipeline_layout_;
    const VkDescriptorSet light_descriptor_set = shadowed ?
        shadowed_spot_descriptor_sets_[
            shadow_descriptor_index] :
        spot_light_descriptor_sets_[image_index_];
    const std::uint32_t* light_dynamic_offsets = shadowed ?
        shadowed_dynamic_offsets.data() : dynamic_offsets.data();
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        light_pipeline);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        light_layout, 0, 1, &light_descriptor_set,
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        light_dynamic_offsets);
    constexpr VkDeviceSize vertex_offset = 0;
    vkCmdBindVertexBuffers(
        command, 0, 1, &mesh.vertex_buffer, &vertex_offset);
    vkCmdBindIndexBuffer(command, mesh.index_buffer, 0, index_type);
    vkCmdDrawIndexed(command, draw.slice.index_count, 1,
        draw.slice.first_index,
        static_cast<std::int32_t>(draw.slice.first_vertex), 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::record_sun_light(const SunLightDraw& draw) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || !lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        image_index_ >= sun_mask_descriptor_sets_.size() ||
        image_index_ >= sun_light_descriptor_sets_.size() ||
        sun_mask_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        sun_light_descriptor_sets_[image_index_] == VK_NULL_HANDLE ||
        sun_mask_pipeline_ == VK_NULL_HANDLE ||
        sun_light_pipeline_ == VK_NULL_HANDLE ||
        sun_volume_vertex_buffer_ == VK_NULL_HANDLE ||
        surface_copy_vertex_buffer_ == VK_NULL_HANDLE ||
        deferred_transform_mapped_ == nullptr ||
        tree_static_globals_mapped_ == nullptr ||
        tree_constants_mapped_ == nullptr ||
        dynamic_light_mapped_ == nullptr ||
        deferred_transform_counts_[frame_index_] >=
            DeferredTransformsPerFrame ||
        tree_constant_counts_[frame_index_] >
            TreeConstantsPerFrame - 2 ||
        light_constant_counts_[frame_index_] >= LightConstantsPerFrame)
    {
        return false;
    }

    const VkDeviceSize transform_index =
        static_cast<VkDeviceSize>(frame_index_) *
            DeferredTransformsPerFrame +
        deferred_transform_counts_[frame_index_]++;
    const VkDeviceSize transform_offset =
        deferred_transform_stride_ * transform_index;
    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    const VkDeviceSize vertex_globals_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize vertex_globals_offset =
        tree_constants_stride_ * vertex_globals_index;
    const VkDeviceSize sun_globals_index =
        static_cast<VkDeviceSize>(frame_index_) * TreeConstantsPerFrame +
        tree_constant_counts_[frame_index_]++;
    const VkDeviceSize sun_globals_offset =
        tree_constants_stride_ * sun_globals_index;
    const VkDeviceSize light_index =
        static_cast<VkDeviceSize>(frame_index_) * LightConstantsPerFrame +
        light_constant_counts_[frame_index_]++;
    const VkDeviceSize light_offset =
        dynamic_light_stride_ * light_index;
    if (transform_offset > std::numeric_limits<std::uint32_t>::max() ||
        static_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        vertex_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        sun_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        light_offset > std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }

    std::memcpy(static_cast<std::byte*>(deferred_transform_mapped_) +
            transform_offset,
        &draw.transforms, sizeof(draw.transforms));
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &draw.static_globals, sizeof(draw.static_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            vertex_globals_offset,
        &draw.vertex_globals, sizeof(draw.vertex_globals));
    std::memcpy(static_cast<std::byte*>(tree_constants_mapped_) +
            sun_globals_offset,
        &draw.sun_globals, sizeof(draw.sun_globals));
    std::memcpy(static_cast<std::byte*>(dynamic_light_mapped_) +
            light_offset,
        &draw.light, sizeof(draw.light));
    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(deferred_transform_memory_,
            deferred_transform_memory_properties_,
            "vmaFlushAllocation(sun transforms)") ||
        !flush_memory(tree_static_globals_memory_,
            tree_static_globals_memory_properties_,
            "vmaFlushAllocation(sun static globals)") ||
        !flush_memory(tree_constants_memory_,
            tree_constants_memory_properties_,
            "vmaFlushAllocation(sun globals)") ||
        !flush_memory(dynamic_light_memory_,
            dynamic_light_memory_properties_,
            "vmaFlushAllocation(sun dynamic light)"))
    {
        return false;
    }

    const VkCommandBuffer command = command_buffers_[image_index_];
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f,
    };
    const VkRect2D scissor = {
        .offset = {.x = 0, .y = 0},
        .extent = swapchain_extent_,
    };
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);

    const std::array<std::uint32_t, 2> mask_offsets = {{
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(light_offset),
    }};
    vkCmdBindPipeline(
        command, VK_PIPELINE_BIND_POINT_GRAPHICS, sun_mask_pipeline_);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        sun_mask_pipeline_layout_, 0, 1,
        &sun_mask_descriptor_sets_[image_index_],
        static_cast<std::uint32_t>(mask_offsets.size()),
        mask_offsets.data());
    constexpr VkDeviceSize vertex_offset = 0;
    vkCmdBindVertexBuffers(
        command, 0, 1, &surface_copy_vertex_buffer_, &vertex_offset);
    vkCmdDraw(command, 4, 1, 0, 0);

    const std::array<std::uint32_t, 5> light_offsets = {{
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(light_offset),
        static_cast<std::uint32_t>(sun_globals_offset),
        static_cast<std::uint32_t>(transform_offset),
        static_cast<std::uint32_t>(vertex_globals_offset),
    }};
    vkCmdBindPipeline(
        command, VK_PIPELINE_BIND_POINT_GRAPHICS, sun_light_pipeline_);
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        sun_light_pipeline_layout_, 0, 1,
        &sun_light_descriptor_sets_[image_index_],
        static_cast<std::uint32_t>(light_offsets.size()),
        light_offsets.data());
    vkCmdBindVertexBuffers(
        command, 0, 1, &sun_volume_vertex_buffer_, &vertex_offset);
    vkCmdDraw(command, 4, 1, 0, 0);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::begin_forward_subpass(const CombineDraw* combine) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || !lighting_subpass_active_ ||
        forward_subpass_active_ ||
        image_index_ >= command_buffers_.size() ||
        image_index_ >= surface_copy_descriptor_sets_.size() ||
        surface_copy_pipeline_ == VK_NULL_HANDLE ||
        surface_copy_vertex_buffer_ == VK_NULL_HANDLE ||
        tree_static_globals_mapped_ == nullptr ||
        combine_globals_mapped_ == nullptr)
        return false;
    CombineDraw ui_only = {};
    if (!combine)
    {
        // R4's render_menu path copies its LDR UI target directly to the
        // backbuffer. R5 still routes that target through combine_2_NAA, so
        // its shared image-correction constants must be neutral rather than
        // zero (zero exposure turns every UI-only frame black).
        ui_only.static_globals.tail[10][0] =
            static_cast<float>(swapchain_extent_.width);
        ui_only.static_globals.tail[10][1] =
            static_cast<float>(swapchain_extent_.height);
        ui_only.static_globals.tail[10][2] =
            1.f / static_cast<float>(swapchain_extent_.width);
        ui_only.static_globals.tail[10][3] =
            1.f / static_cast<float>(swapchain_extent_.height);
        ui_only.static_globals.tail[14][0] = 1.f;
        ui_only.static_globals.tail[14][1] = 1.f;
        ui_only.static_globals.tail[14][2] = 1.f;
    }
    const CombineDraw& constants = combine ? *combine : ui_only;
    const VkDeviceSize static_globals_offset =
        tree_static_globals_stride_ * frame_index_;
    const VkDeviceSize combine_globals_offset =
        combine_globals_stride_ * frame_index_;
    if (static_globals_offset >
            std::numeric_limits<std::uint32_t>::max() ||
        combine_globals_offset >
            std::numeric_limits<std::uint32_t>::max())
    {
        return false;
    }
    std::memcpy(static_cast<std::byte*>(tree_static_globals_mapped_) +
            static_globals_offset,
        &constants.static_globals, sizeof(constants.static_globals));
    std::memcpy(static_cast<std::byte*>(combine_globals_mapped_) +
            combine_globals_offset,
        &constants.globals, sizeof(constants.globals));
    const auto flush_memory = [&](R5VulkanAllocation memory,
                                  VkMemoryPropertyFlags properties,
                                  const char* operation) noexcept {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush_memory(tree_static_globals_memory_,
            tree_static_globals_memory_properties_,
            "vmaFlushAllocation(combine static globals)") ||
        !flush_memory(combine_globals_memory_,
            combine_globals_memory_properties_,
            "vmaFlushAllocation(combine globals)"))
    {
        return false;
    }
    const auto environment_view =
        [this](TextureHandle handle) noexcept {
            if (!valid_handle_value(handle) ||
                handle.owner != resource_owner_ ||
                handle.slot >= textures_.size())
            {
                return neutral_environment_view_;
            }
            const TextureResource& texture = textures_[handle.slot];
            if (!texture.occupied ||
                texture.generation != handle.generation ||
                !texture.info.cube ||
                texture.info.array_layers != 6 ||
                texture.view == VK_NULL_HANDLE)
            {
                return neutral_environment_view_;
            }
            return texture.view;
        };
    const std::array<VkDescriptorImageInfo, 2> environments = {{
        {
            .imageView = environment_view(constants.environment[0]),
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        },
        {
            .imageView = environment_view(constants.environment[1]),
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        },
    }};
    const VkDescriptorImageInfo exposure = {
        .imageView = luminance_supported_ ?
            luminance_history_[frame_index_]
                [luminance_history_source_[frame_index_]].view :
            neutral_light_view_,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const std::array<VkWriteDescriptorSet, 3> environment_writes = {{
        {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = surface_copy_descriptor_sets_[image_index_],
            .dstBinding = 33,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .pImageInfo = &exposure,
        },
        {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = surface_copy_descriptor_sets_[image_index_],
            .dstBinding = 43,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .pImageInfo = &environments[0],
        },
        {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = surface_copy_descriptor_sets_[image_index_],
            .dstBinding = 44,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
            .pImageInfo = &environments[1],
        },
    }};
    vkUpdateDescriptorSets(device_,
        static_cast<std::uint32_t>(environment_writes.size()),
        environment_writes.data(), 0, nullptr);
    luminance_parameters_ = constants;
    const VkCommandBuffer command = command_buffers_[image_index_];
    vkCmdNextSubpass(command, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(
        command, VK_PIPELINE_BIND_POINT_GRAPHICS, surface_copy_pipeline_);
    const std::array<std::uint32_t, 2> dynamic_offsets = {{
        static_cast<std::uint32_t>(static_globals_offset),
        static_cast<std::uint32_t>(combine_globals_offset),
    }};
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        surface_copy_pipeline_layout_, 0, 1,
        &surface_copy_descriptor_sets_[image_index_],
        static_cast<std::uint32_t>(dynamic_offsets.size()),
        dynamic_offsets.data());
    constexpr VkDeviceSize vertex_offset = 0;
    vkCmdBindVertexBuffers(
        command, 0, 1, &surface_copy_vertex_buffer_, &vertex_offset);
    vkCmdDraw(command, 4, 1, 0, 0);
    forward_subpass_active_ = true;
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::set_render_domain(RenderDomain domain) noexcept
{
    if constexpr (GraphOnlyFrameOwnership)
        return frame_acquired_;
    if (!frame_acquired_ || image_index_ >= command_buffers_.size() ||
        static_cast<std::uint8_t>(domain) > static_cast<std::uint8_t>(RenderDomain::CameraAttachedHud))
    {
        return false;
    }
    const float maximum_depth = domain == RenderDomain::World ? 1.0f : 0.02f;
    const VkViewport viewport = {
        .x = 0.0f,
        .y = 0.0f,
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.0f,
        .maxDepth = maximum_depth};
    vkCmdSetViewport(command_buffers_[image_index_], 0, 1, &viewport);
    return !validation_failed_.load(std::memory_order_relaxed);
}

bool VulkanCore::restore_world_depth_range() noexcept
{
    return set_render_domain(RenderDomain::World);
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
        resource.residency = R5SampledImageResidency::Preparing;
        resource.image = anticipated.cube ? neutral_environment_image_ : neutral_light_image_;
        resource.view = anticipated.cube ? neutral_environment_view_ :
            anticipated.array_layers > 1 ? neutral_black_array_view_ : neutral_light_view_;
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
        if (!image.cube)
            fit_texture_budget(image);
        texture.info = {
            .format = image.format, .width = image.width, .height = image.height,
            .mip_levels = image.mip_levels, .array_layers = image.array_layers,
            .cube = image.cube, .srgb = texture_format_srgb(image.format)};
        pending_texture_uploads_.push_back({ticket, std::move(image)});
        sampled_image_streaming_wake_.notify_one();
        return true;
    }
    catch (...)
    {
        sampled_image_ledger_.mark_failed(ticket);
        texture.residency = R5SampledImageResidency::Failed;
        return false;
    }
}

void VulkanCore::fit_texture_budget(R5PreparedSampledImage& image)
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
    if (device_heap.budget == 0)
        return;
    std::uint64_t used = device_heap.usage;
    for (const PendingTextureUpload& pending : pending_texture_uploads_)
        used += pending.image.data.size();
    const std::uint32_t mips = r5_mips_over_budget(image, used, device_heap.budget);
    if (mips == 0)
        return;
    r5_drop_mips(image, mips);
    if (!texture_budget_reported_)
    {
        texture_budget_reported_ = true;
        emit(DiagnosticSeverity::Warning, "texture memory", VK_SUCCESS,
            "Textures now load at a lower resolution: %llu of %llu MB of video memory are used. "
            "A higher texture_lod avoids this; later cases are not reported",
            static_cast<unsigned long long>(used >> 20),
            static_cast<unsigned long long>(device_heap.budget >> 20));
    }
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
    texture.residency = R5SampledImageResidency::Failed;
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

void VulkanCore::submit_sampled_image_uploads(
    std::uint64_t completed_value) noexcept
{
    if (pending_texture_uploads_.empty())
        return;

    struct PreparedCopy
    {
        PendingTextureUpload upload;
        R5SampledImageStagingRange staging;
        SubmittedTextureUpload submitted;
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
            if (sampled_image_ledger_.mark_failed(copy.upload.ticket))
                textures_[copy.upload.ticket.slot].residency =
                    R5SampledImageResidency::Failed;
            continue;
        }
        selected_bytes += copy.upload.image.data.size();
        copies.push_back(std::move(copy));
    }
    pending_texture_uploads_.erase(pending_texture_uploads_.begin(),
        pending_texture_uploads_.begin() + static_cast<std::ptrdiff_t>(selected_count));
    if (copies.empty())
        return;

    SampledImageUploadBatch batch;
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
        if (sampled_image_ledger_.mark_failed(failed.upload.ticket))
            textures_[failed.upload.ticket.slot].residency =
                R5SampledImageResidency::Failed;
    };
    const auto abandon_batch = [&]() noexcept
    {
        sampled_image_staging_layout_.cancel(batch.timeline_value);
        for (PreparedCopy& abandoned : copies)
            fail_copy(abandoned);
        if (batch.command != VK_NULL_HANDLE)
            vkFreeCommandBuffers(device_, sampled_image_command_pool_, 1, &batch.command);
    };

    const auto& layout_chunks = sampled_image_staging_layout_.chunks();
    while (sampled_image_staging_chunks_.size() < layout_chunks.size())
    {
        const auto& layout = layout_chunks[sampled_image_staging_chunks_.size()];
        SampledImageStagingChunk chunk;
        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .size = static_cast<VkDeviceSize>(layout.capacity),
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
    // Later batches must not depend on a chunk that could not be allocated.
    sampled_image_staging_layout_.truncate(sampled_image_staging_chunks_.size());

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
        if (copy.staging.chunk >= sampled_image_staging_chunks_.size())
        {
            fail_copy(copy);
            continue;
        }
        auto& staging = sampled_image_staging_chunks_[copy.staging.chunk];
        std::memcpy(static_cast<std::byte*>(staging.mapped) + copy.staging.offset,
            copy.upload.image.data.data(), copy.upload.image.data.size());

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
        {
            fail_copy(copy);
            continue;
        }
        const VkResult allocation_result = memory_allocator_.allocate_for_image(
            copy.submitted.image, R5VulkanMemoryUsage::Device,
            "R5 streamed sampled image", copy.submitted.memory);
        if (!check_upload(allocation_result, "VMA allocate(R5 streamed sampled image)"))
        {
            fail_copy(copy);
            continue;
        }
        // Commands may only reference a copy that can no longer fail on its own.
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
        {
            fail_copy(copy);
            continue;
        }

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
    for (auto& chunk : sampled_image_staging_chunks_)
    {
        if (!(chunk.properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) &&
            !check_upload(memory_allocator_.flush(chunk.memory),
                "vmaFlushAllocation(R5 sampled-image staging)"))
            return abandon_batch();
    }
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
            texture.residency = R5SampledImageResidency::Failed;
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
            bool affected = material.texture == TextureHandle{resource_owner_, ticket.slot, ticket.generation} ||
                material.lightmap == TextureHandle{resource_owner_, ticket.slot, ticket.generation};
            for (const TextureHandle handle : material.surface_textures.handles)
                affected = affected || handle == TextureHandle{resource_owner_, ticket.slot, ticket.generation};
            if (!affected)
                continue;
            if (material.texture == TextureHandle{resource_owner_, ticket.slot, ticket.generation})
                material.descriptor_set = replacement.descriptor_set;
            if (material.deferred_descriptor_set != VK_NULL_HANDLE)
            {
                retired.sets.push_back(material.deferred_descriptor_set);
                material.deferred_descriptor_set = VK_NULL_HANDLE;
            }
        }
        if (!retired.sets.empty())
            retired_texture_descriptor_sets_.push_back(std::move(retired));
        texture.descriptor_set = replacement.descriptor_set;
        texture.ui_descriptor_set = replacement.ui_descriptor_set;
        texture.image = uploaded->image;
        texture.memory = uploaded->memory;
        texture.view = uploaded->view;
        texture.owns_image = true;
        texture.residency = R5SampledImageResidency::Resident;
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
    sampled_image_staging_layout_ = R5SampledImageStagingLayout{};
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
    collect_retired_sampled_images(completed_value);
    sampled_image_streaming_wake_.notify_one();
    return true;
}

void VulkanCore::sampled_image_upload_worker() noexcept
{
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
        submit_sampled_image_uploads(completed_value);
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
    texture.residency = R5SampledImageResidency::Failed;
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
                    VK_ERROR_INITIALIZATION_FAILED,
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

bool VulkanCore::sampled_image_ready(TextureHandle handle) const noexcept
{
    return valid_handle_value(handle) && handle.owner == resource_owner_ &&
        handle.slot < textures_.size() && textures_[handle.slot].occupied &&
        textures_[handle.slot].generation == handle.generation &&
        textures_[handle.slot].residency == R5SampledImageResidency::Resident;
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
        texture_handle.slot >= textures_.size() ||
        tree_static_globals_buffer_ == VK_NULL_HANDLE ||
        tree_constants_buffer_ == VK_NULL_HANDLE)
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
        if (lightmap_handle.owner != resource_owner_ || lightmap_handle.slot >= textures_.size() ||
            deferred_transform_buffer_ == VK_NULL_HANDLE)
            return {};
        TextureResource& lightmap = textures_[lightmap_handle.slot];
        if (!lightmap.occupied ||
            lightmap.generation != lightmap_handle.generation ||
            lightmap.image == VK_NULL_HANDLE ||
            lightmap.view == VK_NULL_HANDLE ||
            lightmap.material_ref_count ==
                std::numeric_limits<std::uint32_t>::max())
          return {};

        VkDescriptorSetAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount = 1,
            .pSetLayouts = &deferred_static_layout_,
        };
        if (!check(vkAllocateDescriptorSets(device_, &allocate_info,
                &resource.deferred_descriptor_set),
                "vkAllocateDescriptorSets(deferred static material)"))
            return {};
        const VkDescriptorBufferInfo transform_info = {
            .buffer = deferred_transform_buffer_,
            .offset = 0,
            .range = sizeof(DeferredStaticTransformBlock)};
        const VkDescriptorImageInfo clamp_info = {
            .sampler = clamp_sampler_,
            .imageView = VK_NULL_HANDLE,
            .imageLayout = VK_IMAGE_LAYOUT_UNDEFINED};
        const VkDescriptorImageInfo wrap_info = {.sampler = wrap_sampler_,
                                                 .imageView = VK_NULL_HANDLE,
                                                 .imageLayout =
                                                     VK_IMAGE_LAYOUT_UNDEFINED};
        const VkDescriptorImageInfo base_info = {
            .sampler = VK_NULL_HANDLE,
            .imageView = texture.view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo lightmap_info = {
            .sampler = VK_NULL_HANDLE,
            .imageView = lightmap.view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const std::array<VkWriteDescriptorSet, 6> writes = {{
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 0,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .pImageInfo = nullptr,
             .pBufferInfo = &transform_info,
             .pTexelBufferView = nullptr},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 4,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &clamp_info,
             .pBufferInfo = nullptr,
             .pTexelBufferView = nullptr},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 5,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &clamp_info,
             .pBufferInfo = nullptr,
             .pTexelBufferView = nullptr},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 6,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
             .pImageInfo = &wrap_info,
             .pBufferInfo = nullptr,
             .pTexelBufferView = nullptr},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 7,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &base_info,
             .pBufferInfo = nullptr,
             .pTexelBufferView = nullptr},
            {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
             .pNext = nullptr,
             .dstSet = resource.deferred_descriptor_set,
             .dstBinding = 14,
             .dstArrayElement = 0,
             .descriptorCount = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
             .pImageInfo = &lightmap_info,
             .pBufferInfo = nullptr,
             .pTexelBufferView = nullptr},
        }};
        vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
            writes.data(), 0, nullptr);
        resource.lightmap = lightmap_handle;
    }
    else
    {
      VkDescriptorSetAllocateInfo allocate_info = {
          .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
          .descriptorPool = descriptor_pool_,
          .descriptorSetCount = 1,
          .pSetLayouts = &deferred_static_layout_,
      };
      if (!check(vkAllocateDescriptorSets(device_, &allocate_info,
                                          &resource.deferred_descriptor_set),
                 "vkAllocateDescriptorSets(deferred static base material)"))
        return {};
      const VkDescriptorBufferInfo transform_info = {
          .buffer = deferred_transform_buffer_,
          .offset = 0,
          .range = sizeof(DeferredStaticTransformBlock)};
      const VkDescriptorImageInfo clamp_info = {.sampler = clamp_sampler_,
                                                .imageView = VK_NULL_HANDLE,
                                                .imageLayout =
                                                    VK_IMAGE_LAYOUT_UNDEFINED};
      const VkDescriptorImageInfo wrap_info = {.sampler = wrap_sampler_,
                                               .imageView = VK_NULL_HANDLE,
                                               .imageLayout =
                                                   VK_IMAGE_LAYOUT_UNDEFINED};
      const VkDescriptorImageInfo base_info = {
          .sampler = VK_NULL_HANDLE,
          .imageView = texture.view,
          .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      const std::array<VkWriteDescriptorSet, 5> writes = {{
          {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
           .pNext = nullptr,
           .dstSet = resource.deferred_descriptor_set,
           .dstBinding = 0,
           .dstArrayElement = 0,
           .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
           .pImageInfo = nullptr,
           .pBufferInfo = &transform_info,
           .pTexelBufferView = nullptr},
          {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
           .pNext = nullptr,
           .dstSet = resource.deferred_descriptor_set,
           .dstBinding = 4,
           .dstArrayElement = 0,
           .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
           .pImageInfo = &clamp_info,
           .pBufferInfo = nullptr,
           .pTexelBufferView = nullptr},
          {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
           .pNext = nullptr,
           .dstSet = resource.deferred_descriptor_set,
           .dstBinding = 5,
           .dstArrayElement = 0,
           .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
           .pImageInfo = &clamp_info,
           .pBufferInfo = nullptr,
           .pTexelBufferView = nullptr},
          {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
           .pNext = nullptr,
           .dstSet = resource.deferred_descriptor_set,
           .dstBinding = 6,
           .dstArrayElement = 0,
           .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER,
           .pImageInfo = &wrap_info,
           .pBufferInfo = nullptr,
           .pTexelBufferView = nullptr},
          {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
           .pNext = nullptr,
           .dstSet = resource.deferred_descriptor_set,
           .dstBinding = 7,
           .dstArrayElement = 0,
           .descriptorCount = 1,
           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
           .pImageInfo = &base_info,
           .pBufferInfo = nullptr,
           .pTexelBufferView = nullptr},
      }};
      vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
                             writes.data(), 0, nullptr);
    }
    const VkDescriptorBufferInfo static_globals_info = {
        .buffer = tree_static_globals_buffer_,
        .offset = 0,
        .range = sizeof(R4StaticGlobalsBlock),
    };
    const VkDescriptorBufferInfo tree_constants_info = {
        .buffer = tree_constants_buffer_,
        .offset = 0,
        .range = sizeof(TreeConstantsBlock),
    };
    const std::array<VkWriteDescriptorSet, 2> tree_buffer_writes = {{
        {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = resource.deferred_descriptor_set,
            .dstBinding = DeferredStaticResourceBinding::StaticGlobals,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
            .pBufferInfo = &static_globals_info,
        },
        {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = resource.deferred_descriptor_set,
            .dstBinding = DeferredStaticResourceBinding::TreeConstants,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
            .pBufferInfo = &tree_constants_info,
        },
    }};
    vkUpdateDescriptorSets(device_,
        static_cast<std::uint32_t>(tree_buffer_writes.size()),
        tree_buffer_writes.data(), 0, nullptr);
    if (recipe == R4MaterialRecipe::Terrain)
    {
        static constexpr std::array<std::uint32_t, R4MaterialTextureCount>
            terrain_bindings = {
                DeferredStaticResourceBinding::TerrainMaskTexture,
                DeferredStaticResourceBinding::TerrainDetailTextureFirst + 0,
                DeferredStaticResourceBinding::TerrainDetailTextureFirst + 1,
                DeferredStaticResourceBinding::TerrainDetailTextureFirst + 2,
                DeferredStaticResourceBinding::TerrainDetailTextureFirst + 3,
                DeferredStaticResourceBinding::TerrainNormalTextureFirst + 0,
                DeferredStaticResourceBinding::TerrainNormalTextureFirst + 1,
                DeferredStaticResourceBinding::TerrainNormalTextureFirst + 2,
                DeferredStaticResourceBinding::TerrainNormalTextureFirst + 3,
            };
        std::array<VkDescriptorImageInfo, R4MaterialTextureCount> image_infos = {};
        std::array<VkWriteDescriptorSet, R4MaterialTextureCount> writes = {};
        for (std::size_t index = 0; index < surface_textures.handles.size(); ++index)
        {
            const TextureResource& terrain_texture =
                textures_[surface_textures.handles[index].slot];
            image_infos[index] = {
                .sampler = VK_NULL_HANDLE,
                .imageView = terrain_texture.view,
                .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            };
            writes[index] = {
                .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                .pNext = nullptr,
                .dstSet = resource.deferred_descriptor_set,
                .dstBinding = terrain_bindings[index],
                .dstArrayElement = 0,
                .descriptorCount = 1,
                .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                .pImageInfo = &image_infos[index],
                .pBufferInfo = nullptr,
                .pTexelBufferView = nullptr,
            };
        }
        vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()),
            writes.data(), 0, nullptr);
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
        if (resource.deferred_descriptor_set != VK_NULL_HANDLE)
            vkFreeDescriptorSets(device_, descriptor_pool_, 1, &resource.deferred_descriptor_set);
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
    if (material.deferred_descriptor_set != VK_NULL_HANDLE)
        vkFreeDescriptorSets(device_, descriptor_pool_, 1, &material.deferred_descriptor_set);
    material.texture = {};
    material.lightmap = {};
    material.surface_textures = {};
    material.descriptor_set = VK_NULL_HANDLE;
    material.deferred_descriptor_set = VK_NULL_HANDLE;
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
    const std::int64_t left = std::max<std::int64_t>(0, draw.scissor.x);
    const std::int64_t top = std::max<std::int64_t>(0, draw.scissor.y);
    const std::int64_t right = std::min<std::int64_t>(swapchain_extent_.width,
        static_cast<std::int64_t>(draw.scissor.x) + draw.scissor.width);
    const std::int64_t bottom = std::min<std::int64_t>(swapchain_extent_.height,
        static_cast<std::int64_t>(draw.scissor.y) + draw.scissor.height);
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

bool VulkanCore::record_luminance_passes(VkCommandBuffer command)
{
    if (!luminance_supported_)
        return true;
    if (image_index_ >= luminance_64_descriptor_sets_.size() ||
        frame_index_ >= FramesInFlight ||
        luminance_vertex_globals_mapped_ == nullptr ||
        luminance_globals_mapped_ == nullptr)
        return false;

    const std::array<std::array<float, 4>, 3> screen_resolutions = {{
        {{64.f, 64.f, 1.f / 64.f, 1.f / 64.f}},
        {{8.f, 8.f, 1.f / 8.f, 1.f / 8.f}},
        {{1.f, 1.f, 1.f, 1.f}},
    }};
    for (std::uint32_t pass = 0; pass < LuminancePassCount; ++pass)
    {
        const VkDeviceSize offset =
            (frame_index_ * LuminancePassCount + pass) *
            luminance_vertex_globals_stride_;
        std::memset(static_cast<std::byte*>(
                luminance_vertex_globals_mapped_) + offset,
            0, static_cast<std::size_t>(R4StaticGlobalsSize));
        std::memcpy(static_cast<std::byte*>(
                luminance_vertex_globals_mapped_) + offset +
                R4ScreenResolutionOffset,
            screen_resolutions[pass].data(),
            sizeof(screen_resolutions[pass]));
    }
    luminance_adapt_factor_ =
        0.9f * luminance_adapt_factor_ +
        0.1f * luminance_parameters_.frame_delta *
            luminance_parameters_.tonemap_adaptation;
    const float amount = luminance_parameters_.tonemap_amount;
    LuminanceGlobalsBlock globals = {};
    globals.middle_gray[0] = 1.f +
        (luminance_parameters_.tonemap_middle_gray - 1.f) * amount;
    globals.middle_gray[1] = amount;
    globals.middle_gray[2] = 1.f +
        (luminance_parameters_.tonemap_low_luminance - 1.f) * amount;
    globals.middle_gray[3] = luminance_adapt_factor_;
    const VkDeviceSize globals_offset =
        frame_index_ * luminance_globals_stride_;
    std::memcpy(static_cast<std::byte*>(luminance_globals_mapped_) +
            globals_offset, &globals, sizeof(globals));
    const auto flush = [&](R5VulkanAllocation memory,
                           VkMemoryPropertyFlags properties,
                           const char* operation) {
        if (properties & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            return true;
        return check(memory_allocator_.flush(memory), operation);
    };
    if (!flush(luminance_vertex_globals_memory_,
            luminance_vertex_globals_memory_properties_,
            "vmaFlushAllocation(luminance vertex globals)") ||
        !flush(luminance_globals_memory_,
            luminance_globals_memory_properties_,
            "vmaFlushAllocation(luminance globals)"))
        return false;

    const std::uint32_t source_history =
        luminance_history_source_[frame_index_];
    const std::uint32_t destination_history = 1u - source_history;
    const VkDescriptorImageInfo history = {
        .imageView =
            luminance_history_[frame_index_][source_history].view,
        .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
    };
    const VkWriteDescriptorSet history_write = {
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet = luminance_adapt_descriptor_sets_[frame_index_],
        .dstBinding = 33,
        .descriptorCount = 1,
        .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
        .pImageInfo = &history,
    };
    vkUpdateDescriptorSets(device_, 1, &history_write, 0, nullptr);

    const auto draw_pass = [&](VkPipeline pipeline, VkDescriptorSet descriptor,
                               VkBuffer vertex_buffer,
                               VkDeviceSize vertex_offset,
                               LuminanceImage& target,
                               VkExtent2D extent,
                               std::uint32_t pass) {
        VkImageMemoryBarrier to_attachment = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_SHADER_READ_BIT,
            .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = target.image,
            .subresourceRange = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .levelCount = 1,
                .layerCount = 1},
        };
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
            0, nullptr, 0, nullptr, 1, &to_attachment);
        const VkRenderingAttachmentInfo attachment = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
            .imageView = target.view,
            .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        };
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = {.extent = extent},
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &attachment,
        };
        vkCmdBeginRendering(command, &rendering);
        const VkViewport viewport = {
            .width = static_cast<float>(extent.width),
            .height = static_cast<float>(extent.height),
            .minDepth = 0.f,
            .maxDepth = 1.f,
        };
        const VkRect2D scissor = {.extent = extent};
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &scissor);
        vkCmdBindPipeline(
            command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        const std::array<std::uint32_t, 2> offsets = {{
            static_cast<std::uint32_t>(
                (frame_index_ * LuminancePassCount + pass) *
                luminance_vertex_globals_stride_),
            static_cast<std::uint32_t>(globals_offset),
        }};
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
            luminance_pipeline_layout_, 0, 1, &descriptor,
            static_cast<std::uint32_t>(offsets.size()), offsets.data());
        vkCmdBindVertexBuffers(
            command, 0, 1, &vertex_buffer, &vertex_offset);
        vkCmdDraw(command, 4, 1, 0, 0);
        vkCmdEndRendering(command);
        VkImageMemoryBarrier to_sample = to_attachment;
        to_sample.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        to_sample.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        to_sample.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        to_sample.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(command,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
            0, nullptr, 0, nullptr, 1, &to_sample);
    };
    draw_pass(luminance_64_pipeline_,
        luminance_64_descriptor_sets_[image_index_],
        luminance_build_vertex_buffer_, 0,
        luminance_64_[frame_index_], {64, 64}, 0);
    draw_pass(luminance_8_pipeline_,
        luminance_8_descriptor_sets_[frame_index_],
        luminance_filter_vertex_buffer_, 0,
        luminance_8_[frame_index_], {8, 8}, 1);
    constexpr VkDeviceSize AdaptVertexOffset =
        sizeof(float) * (4 + 8 * 4) * 4;
    draw_pass(luminance_adapt_pipeline_,
        luminance_adapt_descriptor_sets_[frame_index_],
        luminance_filter_vertex_buffer_, AdaptVertexOffset,
        luminance_history_[frame_index_][destination_history],
        {1, 1}, 2);
    luminance_history_source_[frame_index_] = destination_history;
    return true;
}

bool VulkanCore::record_post_combine_pass(VkCommandBuffer command)
{
    const auto& final_views =
        frame_resources_.views(R5FrameResource::FinalSdr);
    if (image_index_ >= images_.size() ||
        image_index_ >= final_views.size() ||
        image_index_ >= post_combine_descriptor_sets_.size() ||
        frame_index_ >= FramesInFlight ||
        post_combine_pipeline_ == VK_NULL_HANDLE ||
        post_combine_vertex_buffer_ == VK_NULL_HANDLE ||
        post_combine_globals_mapped_ == nullptr)
        return false;

    const VkDeviceSize globals_offset =
        frame_index_ * post_combine_globals_stride_;
    std::memcpy(static_cast<std::byte*>(post_combine_globals_mapped_) +
            globals_offset,
        &luminance_parameters_.post_globals,
        sizeof(luminance_parameters_.post_globals));
    if (!(post_combine_globals_memory_properties_ &
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT))
    {
        if (!check(memory_allocator_.flush(post_combine_globals_memory_),
                "vmaFlushAllocation(R4 combine_2_NAA globals)"))
            return false;
    }

    VkImageMemoryBarrier to_attachment = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = images_[image_index_],
        .subresourceRange = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .levelCount = 1,
            .layerCount = 1,
        },
    };
    vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
        0, nullptr, 0, nullptr, 1, &to_attachment);

    const VkRenderingAttachmentInfo color_attachment = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
        .imageView = final_views[image_index_],
        .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
        .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
    };
    const VkRenderingInfo rendering = {
        .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
        .renderArea = {.extent = swapchain_extent_},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color_attachment,
    };
    vkCmdBeginRendering(command, &rendering);
    const VkViewport viewport = {
        .width = static_cast<float>(swapchain_extent_.width),
        .height = static_cast<float>(swapchain_extent_.height),
        .minDepth = 0.f,
        .maxDepth = 1.f,
    };
    const VkRect2D scissor = {.extent = swapchain_extent_};
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &scissor);
    vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        post_combine_pipeline_);
    const std::array<std::uint32_t, 2> offsets = {{
        static_cast<std::uint32_t>(
            tree_static_globals_stride_ * frame_index_),
        static_cast<std::uint32_t>(globals_offset),
    }};
    const VkDescriptorSet descriptor =
        post_combine_descriptor_sets_[image_index_];
    vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
        post_combine_pipeline_layout_, 0, 1, &descriptor,
        static_cast<std::uint32_t>(offsets.size()), offsets.data());
    constexpr VkDeviceSize vertex_offset = 0;
    vkCmdBindVertexBuffers(command, 0, 1,
        &post_combine_vertex_buffer_, &vertex_offset);
    vkCmdDraw(command, 4, 1, 0, 0);
    vkCmdEndRendering(command);

    VkImageMemoryBarrier to_present = to_attachment;
    to_present.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    to_present.dstAccessMask = 0;
    to_present.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(command,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0,
        0, nullptr, 0, nullptr, 1, &to_present);
    return true;
}

bool VulkanCore::record_render_graph(VkCommandBuffer command)
{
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
    if (!canonical_geometry_arena_.record_pending(
            command, frame_index_, arena_diagnostics))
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
        [this](std::string source, TextureHandle handle, bool cube, bool array = false)
    {
        R5RenderGraphExternalImage image{std::move(source),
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

    R5RenderGraphFrameExecution execution;
    std::string diagnostics;
    if (!render_graph_layouts_->write_active_frame(
            frame_index_, external_writes, diagnostics))
    {
        emit(DiagnosticSeverity::Error, "record_render_graph descriptors",
            VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
        return false;
    }
    if (!resolve_r5_render_graph_frame_execution(*generation, frame_index_,
            external_images, gameplay_uploads_[frame_index_].resources,
            execution, diagnostics))
    {
        emit(DiagnosticSeverity::Error, "record_render_graph",
            VK_ERROR_INITIALIZATION_FAILED, "%s", diagnostics.c_str());
        return false;
    }
    set_frame_profile_cpu(FrameProfileStage::GraphSetup,
        std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - setup_begin).count());

    FrameProfileSample& profile = frame_profiles_[frame_index_];
    profile.nodes.clear();
    profile.query_count = 0;
    if (frame_profile_gpu_enabled_ && profile.query_pool != VK_NULL_HANDLE)
        vkCmdResetQueryPool(command, profile.query_pool, 0,
            FrameProfileQueryCount);

    const auto record_barriers = [&](std::span<const R5RenderGraphFrameImageBarrier>
                                         barriers,
                                     std::span<const R5RenderGraphFrameBufferBarrier>
                                         buffer_barriers) {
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
        const VkDependencyInfo dependency = {
            .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
            .bufferMemoryBarrierCount =
                static_cast<std::uint32_t>(buffers.size()),
            .pBufferMemoryBarriers = buffers.data(),
            .imageMemoryBarrierCount =
                static_cast<std::uint32_t>(images.size()),
            .pImageMemoryBarriers = images.data(),
        };
        vkCmdPipelineBarrier2(command, &dependency);
    };

    // The first use of a persistent buffer waits for all earlier commands.
    for (const VkBuffer buffer : render_graph_layouts_->take_uncleared_buffers())
        vkCmdFillBuffer(command, buffer, 0, VK_WHOLE_SIZE, 0);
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

    for (const R5RenderGraphFrameStep& step : execution.steps)
    {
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
        if (frame_profile_gpu_enabled_ && profile.query_pool != VK_NULL_HANDLE &&
            profile.query_count + 2 <= FrameProfileQueryCount)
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
            const double cpu_ms = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - node_cpu_begin).count();
            profile.nodes.push_back(
                {std::string(node_name), cpu_ms, query_index});
        };
        if (step.kind == R5RenderGraphFrameStepKind::Compute)
        {
            const R5RenderGraphFrameComputeNode& node =
                execution.compute_nodes[step.index];
            for (const R5RenderGraphFrameBufferClear& clear :
                node.buffer_clears)
            {
                vkCmdFillBuffer(command, clear.buffer, clear.offset,
                    clear.size, clear.value);
            }
            if (!node.buffer_clears.empty())
            {
                std::vector<R5RenderGraphFrameBufferBarrier> clear_barriers;
                clear_barriers.reserve(node.buffer_clears.size());
                for (const R5RenderGraphFrameBufferClear& clear :
                    node.buffer_clears)
                {
                    clear_barriers.push_back(
                        r5_render_graph_clear_to_compute_barrier(clear));
                }
                record_barriers({}, clear_barriers);
            }
            record_barriers(node.image_barriers, node.buffer_barriers);
            const std::uint32_t element_count = node.element_count != 0U ?
                node.element_count :
                r5_stream_draws(gameplay_scene_.draws,
                    R5OrderedStream::None).end;
            if (element_count == 0U)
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
            if (node.element_count == 0U)
            {
                const std::array<std::uint32_t, 2> constants = {
                    element_count, node.view_index};
                vkCmdPushConstants(command, node.pipeline_layout,
                    VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(constants),
                    constants.data());
            }
            vkCmdDispatch(command, (element_count + 63U) / 64U, 1, 1);
            finish_profile_node();
            continue;
        }
        const R5RenderGraphFrameGraphicsNode& node =
            execution.nodes[step.index];
        record_barriers(node.image_barriers, node.buffer_barriers);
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
        const VkRenderingInfo rendering = {
            .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
            .renderArea = node.render_area,
            .layerCount = 1,
            .colorAttachmentCount =
                static_cast<std::uint32_t>(colors.size()),
            .pColorAttachments = colors.data(),
            .pDepthAttachment = node.depth_attachment ? &depth : nullptr,
        };
        vkCmdBeginRendering(command, &rendering);
        const VkViewport viewport = {
            .x = static_cast<float>(node.render_area.offset.x),
            .y = static_cast<float>(node.render_area.offset.y),
            .width = static_cast<float>(node.render_area.extent.width),
            .height = static_cast<float>(node.render_area.extent.height),
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        };
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &node.render_area);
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
            if (node.operation ==
                R5RenderGraphGraphicsOperation::DrawIndirect)
            {
                // A stream can hold a scene draw once for each shadow map, so
                // only its capacity limits the count that culling wrote.
                if (!gameplay_scene_.draws.empty())
                {
                    vkCmdDrawIndirectCount(command, node.indirect_buffer,
                        node.indirect_offset, node.indirect_count_buffer,
                        node.indirect_count_offset, node.indirect_max_draw_count,
                        sizeof(VkDrawIndirectCommand));
                }
            }
            else if (node.operation ==
                R5RenderGraphGraphicsOperation::DrawOrdered)
            {
                // Same vertex and instance contract as a compacted command:
                // SV_InstanceID is the index of the draw record.
                const R5DrawRange range = r5_stream_draws(
                    gameplay_scene_.draws, node.ordered_stream);
                for (std::uint32_t draw = range.first; draw != range.end; ++draw)
                {
                    vkCmdDraw(command,
                        gameplay_scene_.draws[draw].index_count, 1, 0, draw);
                }
            }
            else
            {
                const R5DrawRange range = r5_stream_draws(
                    gameplay_scene_.draws, node.ordered_stream);
                if (node.ordered_stream == R5OrderedStream::None ||
                    range.first != range.end)
                {
                    vkCmdDraw(command, node.vertex_count, 1, 0, 0);
                }
            }
        }
        vkCmdEndRendering(command);
        finish_profile_node();
    }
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
        lighting_subpass_active_ = false;
        forward_subpass_active_ = false;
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
    frame_profiles_[frame_index_].submitted = true;
    image_in_flight_[image_index_] = frame.in_flight;
    if (render_graph_layouts_ && render_graph_layouts_->active())
    {
        std::string diagnostics;
        if (!render_graph_layouts_->notify_frame_submitted(
                frame_index_, diagnostics))
        {
            destroy_screenshot_staging();
            frame_acquired_ = false;
            lighting_subpass_active_ = false;
            forward_subpass_active_ = false;
            return fail("render graph frame submission",
                VK_ERROR_INITIALIZATION_FAILED, diagnostics.c_str());
        }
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
    lighting_subpass_active_ = false;
    forward_subpass_active_ = false;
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
        if (!render_graph_layouts_->stage(layout, resources, synchronization,
                rendering, swapchain_extent_, swapchain_format_, diagnostics))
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
                            index == R5GameplaySamplerPointClamp ?
                            point_clamp_sampler_ : wrap_sampler_;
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
    std::string& diagnostics) noexcept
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
        if (render_graph_layouts_->publish_at_frame_boundary())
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
    deferred_static_lmh_flat_pipeline_.occupied = false;
    if (++deferred_static_lmh_flat_pipeline_.generation == 0)
        deferred_static_lmh_flat_pipeline_.generation = 1;
    deferred_static_flat_pipeline_.occupied = false;
    if (++deferred_static_flat_pipeline_.generation == 0)
        deferred_static_flat_pipeline_.generation = 1;
    deferred_static_lmh_aref_flat_pipeline_.occupied = false;
    if (++deferred_static_lmh_aref_flat_pipeline_.generation == 0)
        deferred_static_lmh_aref_flat_pipeline_.generation = 1;
    deferred_static_aref_flat_pipeline_.occupied = false;
    if (++deferred_static_aref_flat_pipeline_.generation == 0)
        deferred_static_aref_flat_pipeline_.generation = 1;
    deferred_static_terrain_flat_pipeline_.occupied = false;
    if (++deferred_static_terrain_flat_pipeline_.generation == 0)
        deferred_static_terrain_flat_pipeline_.generation = 1;
    for (WorldPipelineResource* model_pipeline : {
             &deferred_model_flat_pipeline_,
             &deferred_model_aref_flat_pipeline_})
    {
        model_pipeline->occupied = false;
        if (++model_pipeline->generation == 0)
            model_pipeline->generation = 1;
    }
    for (WorldPipelineResource* tree_pipeline : {
             &deferred_tree_wind_flat_pipeline_,
             &deferred_tree_static_flat_pipeline_,
             &deferred_tree_wind_blend_flat_pipeline_,
             &deferred_tree_static_blend_flat_pipeline_})
    {
        tree_pipeline->occupied = false;
        if (++tree_pipeline->generation == 0)
            tree_pipeline->generation = 1;
    }
    deferred_lod_pipeline_.occupied = false;
    if (++deferred_lod_pipeline_.generation == 0)
        deferred_lod_pipeline_.generation = 1;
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

void VulkanCore::destroy_luminance_resources() noexcept
{
    if (device_ != VK_NULL_HANDLE)
    {
        std::vector<VkDescriptorSet> descriptors =
            luminance_64_descriptor_sets_;
        for (VkDescriptorSet descriptor : luminance_8_descriptor_sets_)
            if (descriptor != VK_NULL_HANDLE)
                descriptors.push_back(descriptor);
        for (VkDescriptorSet descriptor : luminance_adapt_descriptor_sets_)
            if (descriptor != VK_NULL_HANDLE)
                descriptors.push_back(descriptor);
        if (!descriptors.empty() && descriptor_pool_ != VK_NULL_HANDLE)
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(descriptors.size()),
                descriptors.data());
        for (VkPipeline* pipeline : {
                 &luminance_64_pipeline_,
                 &luminance_8_pipeline_,
                 &luminance_adapt_pipeline_})
        {
            if (*pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, *pipeline, nullptr);
            *pipeline = VK_NULL_HANDLE;
        }
        const auto destroy_image = [&](LuminanceImage& image) {
            if (image.view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, image.view, nullptr);
            if (image.image != VK_NULL_HANDLE)
                vkDestroyImage(device_, image.image, nullptr);
            if (image.memory != VK_NULL_HANDLE)
                memory_allocator_.free(image.memory);
            image = {};
        };
        for (LuminanceImage& image : luminance_64_)
            destroy_image(image);
        for (LuminanceImage& image : luminance_8_)
            destroy_image(image);
        for (auto& history : luminance_history_)
            for (LuminanceImage& image : history)
                destroy_image(image);
        if (luminance_build_vertex_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, luminance_build_vertex_buffer_, nullptr);
        if (luminance_build_vertex_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(luminance_build_vertex_memory_);
        if (luminance_filter_vertex_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, luminance_filter_vertex_buffer_, nullptr);
        if (luminance_filter_vertex_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(luminance_filter_vertex_memory_);
    }
    luminance_64_descriptor_sets_.clear();
    luminance_8_descriptor_sets_.fill(VK_NULL_HANDLE);
    luminance_adapt_descriptor_sets_.fill(VK_NULL_HANDLE);
    luminance_build_vertex_buffer_ = VK_NULL_HANDLE;
    luminance_build_vertex_memory_ = VK_NULL_HANDLE;
    luminance_filter_vertex_buffer_ = VK_NULL_HANDLE;
    luminance_filter_vertex_memory_ = VK_NULL_HANDLE;
    luminance_history_source_.fill(0);
    luminance_parameters_ = {};
    luminance_adapt_factor_ = 0.5f;
}

void VulkanCore::destroy_swapchain() noexcept
{
    destroy_luminance_resources();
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
        for (VkFramebuffer framebuffer : framebuffers_)
        {
            if (framebuffer != VK_NULL_HANDLE)
                vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
        destroy_ui_pipelines();
        if (bootstrap_sampled_opaque_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, bootstrap_sampled_opaque_pipeline_.pipeline, nullptr);
        if (bootstrap_world_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, bootstrap_world_pipeline_.pipeline, nullptr);
        if (deferred_static_lmh_flat_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, deferred_static_lmh_flat_pipeline_.pipeline, nullptr);
        if (deferred_static_flat_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, deferred_static_flat_pipeline_.pipeline, nullptr);
        if (deferred_static_lmh_aref_flat_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, deferred_static_lmh_aref_flat_pipeline_.pipeline, nullptr);
        if (deferred_static_aref_flat_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, deferred_static_aref_flat_pipeline_.pipeline, nullptr);
        if (deferred_static_terrain_flat_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, deferred_static_terrain_flat_pipeline_.pipeline, nullptr);
        for (WorldPipelineResource* model_pipeline : {
                 &deferred_model_flat_pipeline_,
                 &deferred_model_aref_flat_pipeline_})
        {
            if (model_pipeline->pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, model_pipeline->pipeline, nullptr);
            model_pipeline->pipeline = VK_NULL_HANDLE;
        }
        for (WorldPipelineResource* tree_pipeline : {
                 &deferred_tree_wind_flat_pipeline_,
                 &deferred_tree_static_flat_pipeline_,
                 &deferred_tree_wind_blend_flat_pipeline_,
                 &deferred_tree_static_blend_flat_pipeline_})
        {
            if (tree_pipeline->pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, tree_pipeline->pipeline, nullptr);
            tree_pipeline->pipeline = VK_NULL_HANDLE;
        }
        if (deferred_lod_pipeline_.pipeline != VK_NULL_HANDLE)
            vkDestroyPipeline(
                device_, deferred_lod_pipeline_.pipeline, nullptr);
        deferred_lod_pipeline_.pipeline = VK_NULL_HANDLE;
        if (surface_copy_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, surface_copy_pipeline_, nullptr);
        surface_copy_pipeline_ = VK_NULL_HANDLE;
        if (post_combine_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, post_combine_pipeline_, nullptr);
        post_combine_pipeline_ = VK_NULL_HANDLE;
        if (point_light_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, point_light_pipeline_, nullptr);
        point_light_pipeline_ = VK_NULL_HANDLE;
        if (reflected_light_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, reflected_light_pipeline_, nullptr);
        reflected_light_pipeline_ = VK_NULL_HANDLE;
        if (spot_light_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, spot_light_pipeline_, nullptr);
        spot_light_pipeline_ = VK_NULL_HANDLE;
        if (shadowed_spot_light_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(
                device_, shadowed_spot_light_pipeline_, nullptr);
        shadowed_spot_light_pipeline_ = VK_NULL_HANDLE;
        if (light_mask_back_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, light_mask_back_pipeline_, nullptr);
        light_mask_back_pipeline_ = VK_NULL_HANDLE;
        if (light_mask_front_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, light_mask_front_pipeline_, nullptr);
        light_mask_front_pipeline_ = VK_NULL_HANDLE;
        if (sun_mask_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, sun_mask_pipeline_, nullptr);
        sun_mask_pipeline_ = VK_NULL_HANDLE;
        if (sun_light_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, sun_light_pipeline_, nullptr);
        sun_light_pipeline_ = VK_NULL_HANDLE;
        for (VkPipeline& pipeline : emissive_pipelines_)
        {
            if (pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        if (render_pass_ != VK_NULL_HANDLE)
            vkDestroyRenderPass(device_, render_pass_, nullptr);
        if (!surface_copy_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    surface_copy_descriptor_sets_.size()),
                surface_copy_descriptor_sets_.data());
        }
        surface_copy_descriptor_sets_.clear();
        if (!post_combine_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    post_combine_descriptor_sets_.size()),
                post_combine_descriptor_sets_.data());
        }
        post_combine_descriptor_sets_.clear();
        if (!point_light_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    point_light_descriptor_sets_.size()),
                point_light_descriptor_sets_.data());
        }
        point_light_descriptor_sets_.clear();
        if (!spot_light_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    spot_light_descriptor_sets_.size()),
                spot_light_descriptor_sets_.data());
        }
        spot_light_descriptor_sets_.clear();
        if (!shadowed_spot_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    shadowed_spot_descriptor_sets_.size()),
                shadowed_spot_descriptor_sets_.data());
        }
        shadowed_spot_descriptor_sets_.clear();
        if (!sun_mask_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    sun_mask_descriptor_sets_.size()),
                sun_mask_descriptor_sets_.data());
        }
        sun_mask_descriptor_sets_.clear();
        if (!sun_light_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    sun_light_descriptor_sets_.size()),
                sun_light_descriptor_sets_.data());
        }
        sun_light_descriptor_sets_.clear();
        if (!emissive_descriptor_sets_.empty() &&
            descriptor_pool_ != VK_NULL_HANDLE)
        {
            vkFreeDescriptorSets(device_, descriptor_pool_,
                static_cast<std::uint32_t>(
                    emissive_descriptor_sets_.size()),
                emissive_descriptor_sets_.data());
        }
        emissive_descriptor_sets_.clear();
        if (surface_copy_vertex_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, surface_copy_vertex_buffer_, nullptr);
        surface_copy_vertex_buffer_ = VK_NULL_HANDLE;
        if (surface_copy_vertex_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(surface_copy_vertex_memory_);
        surface_copy_vertex_memory_ = VK_NULL_HANDLE;
        if (post_combine_vertex_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, post_combine_vertex_buffer_, nullptr);
        post_combine_vertex_buffer_ = VK_NULL_HANDLE;
        if (post_combine_vertex_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(post_combine_vertex_memory_);
        post_combine_vertex_memory_ = VK_NULL_HANDLE;
        if (sun_volume_vertex_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, sun_volume_vertex_buffer_, nullptr);
        sun_volume_vertex_buffer_ = VK_NULL_HANDLE;
        if (sun_volume_vertex_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(sun_volume_vertex_memory_);
        sun_volume_vertex_memory_ = VK_NULL_HANDLE;
        frame_resources_.reset();
    }
    framebuffers_.clear();
    // Swapchain retirement removes only the Vulkan payload. The logical slot
    // and generation remain stable so already-published handles survive recreation.
    for (WorldPipelineResource* resource : { &deferred_static_flat_pipeline_,
             &deferred_static_lmh_flat_pipeline_,
             &deferred_static_aref_flat_pipeline_,
             &deferred_static_lmh_aref_flat_pipeline_,
             &deferred_static_terrain_flat_pipeline_,
             &deferred_model_flat_pipeline_,
             &deferred_model_aref_flat_pipeline_,
             &deferred_tree_wind_flat_pipeline_,
             &deferred_tree_static_flat_pipeline_,
             &deferred_tree_wind_blend_flat_pipeline_,
             &deferred_tree_static_blend_flat_pipeline_,
             &deferred_lod_pipeline_,
             &bootstrap_sampled_opaque_pipeline_, &bootstrap_world_pipeline_ })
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
    surface_copy_pipeline_ = VK_NULL_HANDLE;
    post_combine_pipeline_ = VK_NULL_HANDLE;
    point_light_pipeline_ = VK_NULL_HANDLE;
    reflected_light_pipeline_ = VK_NULL_HANDLE;
    spot_light_pipeline_ = VK_NULL_HANDLE;
    shadowed_spot_light_pipeline_ = VK_NULL_HANDLE;
    light_mask_back_pipeline_ = VK_NULL_HANDLE;
    light_mask_front_pipeline_ = VK_NULL_HANDLE;
    sun_mask_pipeline_ = VK_NULL_HANDLE;
    sun_light_pipeline_ = VK_NULL_HANDLE;
    emissive_pipelines_.fill(VK_NULL_HANDLE);
    surface_copy_vertex_buffer_ = VK_NULL_HANDLE;
    surface_copy_vertex_memory_ = VK_NULL_HANDLE;
    post_combine_vertex_buffer_ = VK_NULL_HANDLE;
    post_combine_vertex_memory_ = VK_NULL_HANDLE;
    sun_volume_vertex_buffer_ = VK_NULL_HANDLE;
    sun_volume_vertex_memory_ = VK_NULL_HANDLE;
    surface_copy_descriptor_sets_.clear();
    post_combine_descriptor_sets_.clear();
    point_light_descriptor_sets_.clear();
    spot_light_descriptor_sets_.clear();
    shadowed_spot_descriptor_sets_.clear();
    sun_mask_descriptor_sets_.clear();
    sun_light_descriptor_sets_.clear();
    emissive_descriptor_sets_.clear();
    frame_recipe_ = {};
    images_.clear();
    image_in_flight_.clear();

    if (device_ != VK_NULL_HANDLE && swapchain_ != VK_NULL_HANDLE)
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
    swapchain_format_ = VK_FORMAT_UNDEFINED;
    swapchain_extent_ = {};
    swapchain_transfer_source_ = false;
    luminance_supported_ = false;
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
        gameplay_static_cache_ = {};
        gameplay_static_cache_reported_ = false;
        retired_mesh_generations_.resize(std::max(retired_mesh_generations_.size(), meshes_.size()), 1);
        for (std::size_t slot = 0; slot < meshes_.size(); ++slot)
        {
            MeshResource& mesh = meshes_[slot];
            destroy_mesh_resource(mesh);
            std::uint32_t generation = mesh.generation + 1;
            if (generation == 0)
                generation = 1;
            retired_mesh_generations_[slot] = generation;
        }
        meshes_.clear();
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
            material.deferred_descriptor_set = VK_NULL_HANDLE;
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
        if (deferred_static_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(device_, deferred_static_pipeline_layout_, nullptr);
        deferred_static_pipeline_layout_ = VK_NULL_HANDLE;
        if (surface_copy_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(device_, surface_copy_pipeline_layout_, nullptr);
        surface_copy_pipeline_layout_ = VK_NULL_HANDLE;
        if (luminance_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, luminance_pipeline_layout_, nullptr);
        luminance_pipeline_layout_ = VK_NULL_HANDLE;
        if (post_combine_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, post_combine_pipeline_layout_, nullptr);
        post_combine_pipeline_layout_ = VK_NULL_HANDLE;
        if (point_light_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, point_light_pipeline_layout_, nullptr);
        point_light_pipeline_layout_ = VK_NULL_HANDLE;
        if (spot_light_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, spot_light_pipeline_layout_, nullptr);
        spot_light_pipeline_layout_ = VK_NULL_HANDLE;
        if (shadowed_spot_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, shadowed_spot_pipeline_layout_, nullptr);
        shadowed_spot_pipeline_layout_ = VK_NULL_HANDLE;
        if (sun_mask_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, sun_mask_pipeline_layout_, nullptr);
        sun_mask_pipeline_layout_ = VK_NULL_HANDLE;
        if (sun_light_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, sun_light_pipeline_layout_, nullptr);
        sun_light_pipeline_layout_ = VK_NULL_HANDLE;
        if (emissive_pipeline_layout_ != VK_NULL_HANDLE)
            vkDestroyPipelineLayout(
                device_, emissive_pipeline_layout_, nullptr);
        emissive_pipeline_layout_ = VK_NULL_HANDLE;
        if (clamp_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, clamp_sampler_, nullptr);
        clamp_sampler_ = VK_NULL_HANDLE;
        if (point_clamp_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, point_clamp_sampler_, nullptr);
        point_clamp_sampler_ = VK_NULL_HANDLE;
        if (wrap_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(device_, wrap_sampler_, nullptr);
        wrap_sampler_ = VK_NULL_HANDLE;
        if (shadow_compare_sampler_ != VK_NULL_HANDLE)
            vkDestroySampler(
                device_, shadow_compare_sampler_, nullptr);
        shadow_compare_sampler_ = VK_NULL_HANDLE;
        if (deferred_transform_mapped_)
            memory_allocator_.unmap(deferred_transform_memory_);
        deferred_transform_mapped_ = nullptr;
        if (deferred_transform_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, deferred_transform_buffer_, nullptr);
        deferred_transform_buffer_ = VK_NULL_HANDLE;
        if (deferred_transform_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(deferred_transform_memory_);
        deferred_transform_memory_ = VK_NULL_HANDLE;
        deferred_transform_stride_ = 0;
        deferred_transform_memory_properties_ = 0;
        deferred_transform_counts_.fill(0);
        if (tree_static_globals_mapped_)
            memory_allocator_.unmap(tree_static_globals_memory_);
        tree_static_globals_mapped_ = nullptr;
        if (tree_static_globals_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, tree_static_globals_buffer_, nullptr);
        tree_static_globals_buffer_ = VK_NULL_HANDLE;
        if (tree_static_globals_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(tree_static_globals_memory_);
        tree_static_globals_memory_ = VK_NULL_HANDLE;
        tree_static_globals_stride_ = 0;
        tree_static_globals_memory_properties_ = 0;
        if (tree_constants_mapped_)
            memory_allocator_.unmap(tree_constants_memory_);
        tree_constants_mapped_ = nullptr;
        if (tree_constants_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, tree_constants_buffer_, nullptr);
        tree_constants_buffer_ = VK_NULL_HANDLE;
        if (tree_constants_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(tree_constants_memory_);
        tree_constants_memory_ = VK_NULL_HANDLE;
        tree_constants_stride_ = 0;
        tree_constants_memory_properties_ = 0;
        tree_constant_counts_.fill(0);
        if (dynamic_light_mapped_)
            memory_allocator_.unmap(dynamic_light_memory_);
        dynamic_light_mapped_ = nullptr;
        if (dynamic_light_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, dynamic_light_buffer_, nullptr);
        dynamic_light_buffer_ = VK_NULL_HANDLE;
        if (dynamic_light_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(dynamic_light_memory_);
        dynamic_light_memory_ = VK_NULL_HANDLE;
        dynamic_light_stride_ = 0;
        dynamic_light_memory_properties_ = 0;
        light_constant_counts_.fill(0);
        if (combine_globals_mapped_)
            memory_allocator_.unmap(combine_globals_memory_);
        combine_globals_mapped_ = nullptr;
        if (combine_globals_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, combine_globals_buffer_, nullptr);
        combine_globals_buffer_ = VK_NULL_HANDLE;
        if (combine_globals_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(combine_globals_memory_);
        combine_globals_memory_ = VK_NULL_HANDLE;
        combine_globals_stride_ = 0;
        combine_globals_memory_properties_ = 0;
        if (post_combine_globals_mapped_)
            memory_allocator_.unmap(post_combine_globals_memory_);
        post_combine_globals_mapped_ = nullptr;
        if (post_combine_globals_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, post_combine_globals_buffer_, nullptr);
        post_combine_globals_buffer_ = VK_NULL_HANDLE;
        if (post_combine_globals_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(post_combine_globals_memory_);
        post_combine_globals_memory_ = VK_NULL_HANDLE;
        post_combine_globals_stride_ = 0;
        post_combine_globals_memory_properties_ = 0;
        if (luminance_vertex_globals_mapped_)
            memory_allocator_.unmap(luminance_vertex_globals_memory_);
        luminance_vertex_globals_mapped_ = nullptr;
        if (luminance_vertex_globals_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(
                device_, luminance_vertex_globals_buffer_, nullptr);
        luminance_vertex_globals_buffer_ = VK_NULL_HANDLE;
        if (luminance_vertex_globals_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(luminance_vertex_globals_memory_);
        luminance_vertex_globals_memory_ = VK_NULL_HANDLE;
        luminance_vertex_globals_stride_ = 0;
        luminance_vertex_globals_memory_properties_ = 0;
        if (luminance_globals_mapped_)
            memory_allocator_.unmap(luminance_globals_memory_);
        luminance_globals_mapped_ = nullptr;
        if (luminance_globals_buffer_ != VK_NULL_HANDLE)
            vkDestroyBuffer(device_, luminance_globals_buffer_, nullptr);
        luminance_globals_buffer_ = VK_NULL_HANDLE;
        if (luminance_globals_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(luminance_globals_memory_);
        luminance_globals_memory_ = VK_NULL_HANDLE;
        luminance_globals_stride_ = 0;
        luminance_globals_memory_properties_ = 0;
        if (material_lut_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(device_, material_lut_view_, nullptr);
        material_lut_view_ = VK_NULL_HANDLE;
        if (material_lut_image_ != VK_NULL_HANDLE)
            vkDestroyImage(device_, material_lut_image_, nullptr);
        material_lut_image_ = VK_NULL_HANDLE;
        if (material_lut_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(material_lut_memory_);
        material_lut_memory_ = VK_NULL_HANDLE;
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
        if (neutral_shadow_view_ != VK_NULL_HANDLE)
            vkDestroyImageView(
                device_, neutral_shadow_view_, nullptr);
        neutral_shadow_view_ = VK_NULL_HANDLE;
        if (neutral_shadow_image_ != VK_NULL_HANDLE)
            vkDestroyImage(
                device_, neutral_shadow_image_, nullptr);
        neutral_shadow_image_ = VK_NULL_HANDLE;
        if (neutral_shadow_memory_ != VK_NULL_HANDLE)
            memory_allocator_.free(neutral_shadow_memory_);
        neutral_shadow_memory_ = VK_NULL_HANDLE;
        if (spot_shadow_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(device_, spot_shadow_pipeline_, nullptr);
        spot_shadow_pipeline_ = VK_NULL_HANDLE;
        if (spot_shadow_model_aref_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(
                device_, spot_shadow_model_aref_pipeline_, nullptr);
        spot_shadow_model_aref_pipeline_ = VK_NULL_HANDLE;
        if (spot_shadow_static_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(
                device_, spot_shadow_static_pipeline_, nullptr);
        spot_shadow_static_pipeline_ = VK_NULL_HANDLE;
        if (spot_shadow_static_aref_pipeline_ != VK_NULL_HANDLE)
            vkDestroyPipeline(
                device_, spot_shadow_static_aref_pipeline_, nullptr);
        spot_shadow_static_aref_pipeline_ = VK_NULL_HANDLE;
        for (VkPipeline& pipeline : spot_shadow_tree_pipelines_)
        {
            if (pipeline != VK_NULL_HANDLE)
                vkDestroyPipeline(device_, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        for (SpotShadowPageResource& page : spot_shadow_pages_)
        {
            if (page.query_pool != VK_NULL_HANDLE)
                vkDestroyQueryPool(
                    device_, page.query_pool, nullptr);
            if (page.view != VK_NULL_HANDLE)
                vkDestroyImageView(device_, page.view, nullptr);
            if (page.image != VK_NULL_HANDLE)
                vkDestroyImage(device_, page.image, nullptr);
            if (page.memory != VK_NULL_HANDLE)
                memory_allocator_.free(page.memory);
        }
        spot_shadow_pages_.clear();
        for (VkFence& fence : spot_shadow_fences_)
        {
            if (fence != VK_NULL_HANDLE)
                vkDestroyFence(device_, fence, nullptr);
            fence = VK_NULL_HANDLE;
        }
        spot_shadow_command_buffers_.fill(VK_NULL_HANDLE);
        spot_shadow_submission_pending_.fill(false);
        for (auto& casters : spot_shadow_query_casters_)
            casters.clear();
        spot_shadow_query_reported_ = false;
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
        if (deferred_static_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(device_, deferred_static_layout_, nullptr);
        deferred_static_layout_ = VK_NULL_HANDLE;
        if (surface_copy_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(device_, surface_copy_layout_, nullptr);
        surface_copy_layout_ = VK_NULL_HANDLE;
        if (luminance_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, luminance_layout_, nullptr);
        luminance_layout_ = VK_NULL_HANDLE;
        if (post_combine_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, post_combine_layout_, nullptr);
        post_combine_layout_ = VK_NULL_HANDLE;
        if (point_light_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, point_light_layout_, nullptr);
        point_light_layout_ = VK_NULL_HANDLE;
        if (spot_light_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, spot_light_layout_, nullptr);
        spot_light_layout_ = VK_NULL_HANDLE;
        if (shadowed_spot_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, shadowed_spot_layout_, nullptr);
        shadowed_spot_layout_ = VK_NULL_HANDLE;
        if (sun_mask_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, sun_mask_layout_, nullptr);
        sun_mask_layout_ = VK_NULL_HANDLE;
        if (sun_light_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, sun_light_layout_, nullptr);
        sun_light_layout_ = VK_NULL_HANDLE;
        if (emissive_layout_ != VK_NULL_HANDLE)
            vkDestroyDescriptorSetLayout(
                device_, emissive_layout_, nullptr);
        emissive_layout_ = VK_NULL_HANDLE;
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
    lighting_subpass_active_ = false;
    forward_subpass_active_ = false;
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
