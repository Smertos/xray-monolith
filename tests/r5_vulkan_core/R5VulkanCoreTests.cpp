#include "R5VulkanCore.h"
#include "R5DdsImage.h"
#include "R5PipelineCacheFile.h"
#include "R5RenderGraphVulkanLayout.h"
#include "R5SavePicture.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace r5_vulkan_core_tests
{
using namespace xray::render::r5;
using namespace xray::render::r5::detail;

[[noreturn]] void Fail(const std::string& message)
{
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
}

void Require(bool condition, const std::string& message)
{
    if (!condition)
        Fail(message);
}

CapabilityRejections Rejection(CapabilityRejection rejection)
{
    return static_cast<CapabilityRejections>(rejection);
}

CapabilityFacts SupportedCapability(const char* name = "supported")
{
    CapabilityFacts facts;
    facts.api_version = VK_API_VERSION_1_3;
    facts.device_type = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    facts.max_image_dimension_2d = 8192;
    facts.swapchain_extension = true;
    facts.swapchain_maintenance1_khr_extension = true;
    facts.swapchain_maintenance1_khr_feature = true;
    facts.graphics_queue = true;
    facts.present_queue = true;
    facts.unified_graphics_present_queue = true;
    facts.surface_formats = true;
    facts.present_modes = true;
    facts.color_attachment = true;
    facts.dynamic_rendering = true;
    facts.synchronization2 = true;
    facts.descriptor_indexing = true;
    facts.draw_indirect_count = true;
    facts.timeline_semaphore = true;
    facts.buffer_device_address = true;
    facts.shader_int64 = true;
    facts.device_name = name;
    return facts;
}

class NullSurfaceProvider final : public VulkanSurfaceProvider
{
public:
    PFN_vkGetInstanceProcAddr get_instance_proc_addr() noexcept override
    {
        return nullptr;
    }
    bool required_instance_extensions(
        std::vector<const char*>&) noexcept override
    {
        return false;
    }
    bool create_surface(VkInstance, VkSurfaceKHR&) noexcept override
    {
        return false;
    }
    void destroy_surface(VkInstance, VkSurfaceKHR) noexcept override {}
    const char* error_string() const noexcept override
    {
        return "null test surface provider";
    }
};

void RenderGraphLayoutPublicationRequiresADeviceFrameBoundary()
{
    static_assert(VulkanCore::FramesInFlight ==
        R5RenderGraphVulkanLayoutOwner::DefaultFramesInFlight);
    NullSurfaceProvider surface;
    VulkanCore core(surface);
    R5RenderGraphLayoutPlan plan;
    std::string diagnostics;
    Require(!core.stage_render_graph_layout(plan, diagnostics) &&
            !diagnostics.empty(),
        "uninitialized core accepted a staged render-graph layout");
    diagnostics.clear();
    Require(!core.publish_render_graph_layout_at_frame_boundary(diagnostics) &&
            !diagnostics.empty(),
        "uninitialized core published a render-graph layout");
    Require(core.active_render_graph_layout() == nullptr &&
            core.pending_render_graph_layout() == nullptr,
        "uninitialized core exposed a render-graph generation");
}

void PipelineCacheFileIsAcceptedOnlyByItsDriver()
{
    VkPhysicalDeviceProperties device = {};
    device.vendorID = 0x8086;
    device.deviceID = 0x46a6;
    device.driverVersion = 7;
    device.pipelineCacheUUID[3] = 9;
    VkPipelineCacheHeaderVersionOne header = {
        .headerSize = sizeof(VkPipelineCacheHeaderVersionOne),
        .headerVersion = VK_PIPELINE_CACHE_HEADER_VERSION_ONE,
        .vendorID = device.vendorID, .deviceID = device.deviceID};
    header.pipelineCacheUUID[3] = 9;
    const auto encode = [&] {
        std::vector<std::byte> data(sizeof(header) + 5, std::byte{42});
        std::memcpy(data.data(), &header, sizeof(header));
        return encode_pipeline_cache_file(device, data);
    };
    const std::vector<std::byte> file = encode();
    const auto decoded = decode_pipeline_cache_file(device, file);
    Require(decoded.size() == sizeof(header) + 5 && decoded.back() == std::byte{42} &&
            std::memcmp(decoded.data(), &header, sizeof(header)) == 0,
        "an intact pipeline cache was rejected or changed");

    for (std::size_t size = 0; size != file.size(); ++size)
        Require(decode_pipeline_cache_file(device, std::span(file).first(size)).empty(),
            "a truncated pipeline cache was accepted");
    for (std::size_t index = 0; index != file.size(); ++index)
    {
        std::vector<std::byte> damaged = file;
        damaged[index] ^= std::byte{1};
        Require(decode_pipeline_cache_file(device, damaged).empty(),
            "a damaged pipeline cache was accepted");
    }
    const auto rejected_by = [&](auto change) {
        VkPhysicalDeviceProperties other = device;
        change(other);
        return decode_pipeline_cache_file(other, file).empty();
    };
    Require(rejected_by([](auto& other) { ++other.driverVersion; }) &&
            rejected_by([](auto& other) { ++other.vendorID; }) &&
            rejected_by([](auto& other) { ++other.deviceID; }) &&
            rejected_by([](auto& other) { ++other.pipelineCacheUUID[15]; }),
        "a pipeline cache of another driver was accepted");
    header.headerSize = 16;
    Require(decode_pipeline_cache_file(device, encode()).empty(),
        "a pipeline cache with a short Vulkan header was accepted");
}

void DeferredStaticContractMatchesReflectedR4Abi()
{
    const VertexLayout layout = vertex_deferred_static_lmh_layout();
    Require(layout.stride == 32 && layout.attribute_count == 6,
        "lightmapped deferred-static vertex layout shape changed");

    const std::array<VertexAttribute, 6> expected = {{
        {VertexSemantic::Normal, 0, VertexFormat::Rgba8Unorm, 12},
        {VertexSemantic::Tangent, 0, VertexFormat::Rgba8Unorm, 16},
        {VertexSemantic::Binormal, 0, VertexFormat::Rgba8Unorm, 20},
        {VertexSemantic::TexCoord, 0, VertexFormat::Sint16x2, 24},
        {VertexSemantic::TexCoord, 1, VertexFormat::Sint16x2, 28},
        {VertexSemantic::Position, 0, VertexFormat::Float32x3, 0},
    }};
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        Require(layout.attributes[index].semantic == expected[index].semantic &&
                layout.attributes[index].semantic_index == expected[index].semantic_index &&
                layout.attributes[index].format == expected[index].format &&
                layout.attributes[index].offset == expected[index].offset,
            "lightmapped deferred-static SPIR-V location mapping changed");
    }

    const VertexLayout model_layout = vertex_deferred_model_layout();
    Require(model_layout.stride == 60 &&
            model_layout.attribute_count == 5,
        "deferred-model vertex layout shape changed");
    const std::array<VertexAttribute, 5> expected_model = {{
        {VertexSemantic::Position, 0, VertexFormat::Float32x4, 0},
        {VertexSemantic::Normal, 0, VertexFormat::Float32x3, 16},
        {VertexSemantic::Tangent, 0, VertexFormat::Float32x3, 28},
        {VertexSemantic::Binormal, 0, VertexFormat::Float32x3, 40},
        {VertexSemantic::TexCoord, 0, VertexFormat::Float32x2, 52},
    }};
    for (std::size_t index = 0; index < expected_model.size(); ++index)
    {
        Require(model_layout.attributes[index].semantic ==
                    expected_model[index].semantic &&
                model_layout.attributes[index].format ==
                    expected_model[index].format &&
                model_layout.attributes[index].offset ==
                    expected_model[index].offset,
            "deferred-model SPIR-V location mapping changed");
    }

    Require(offsetof(DeferredStaticTransformBlock, world_view_projection) == 0 &&
            offsetof(DeferredStaticTransformBlock, world_view) == 64 &&
            offsetof(DeferredStaticTransformBlock, world) == 112 &&
            offsetof(DeferredStaticTransformBlock, material) == 160 &&
            offsetof(DeferredStaticTransformBlock, hemi_cube_positive_faces) == 176 &&
            offsetof(DeferredStaticTransformBlock, hemi_cube_negative_faces) == 192 &&
            offsetof(DeferredStaticTransformBlock, detail_parameters) == 208,
        "deferred-static dynamic_transforms offsets changed");

    Require(DeferredStaticResourceBinding::DescriptorSet == 0 &&
            DeferredStaticResourceBinding::DynamicTransforms == 0 &&
            DeferredStaticResourceBinding::BaseSampler == 6 &&
            DeferredStaticResourceBinding::BaseTexture == 7 &&
            DeferredStaticResourceBinding::BumpTexture == 9 &&
            DeferredStaticResourceBinding::BumpErrorTexture == 10 &&
            DeferredStaticResourceBinding::GBufferAttachmentCount == 2,
        "deferred-static descriptor or G-buffer contract changed");
}

void TreeContractMatchesReflectedR4Abi()
{
    const VertexLayout layout = vertex_tree_layout();
    Require(layout.stride == 32 && layout.attribute_count == 5,
        "tree vertex layout shape changed");
    const std::array<VertexAttribute, 5> expected = {{
        {VertexSemantic::Position, 0, VertexFormat::Float32x3, 0},
        {VertexSemantic::Normal, 0, VertexFormat::Rgba8Unorm, 12},
        {VertexSemantic::Tangent, 0, VertexFormat::Rgba8Unorm, 16},
        {VertexSemantic::Binormal, 0, VertexFormat::Rgba8Unorm, 20},
        {VertexSemantic::TexCoord, 0, VertexFormat::Sint16x4, 24},
    }};
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        Require(layout.attributes[index].semantic == expected[index].semantic &&
                layout.attributes[index].semantic_index == expected[index].semantic_index &&
                layout.attributes[index].format == expected[index].format &&
                layout.attributes[index].offset == expected[index].offset,
            "tree SPIR-V location mapping changed");
    }
    Require(offsetof(R4StaticGlobalsBlock, view) == 0 &&
            offsetof(R4StaticGlobalsBlock, inverse_view) == 48 &&
            offsetof(R4StaticGlobalsBlock, projection) == 96 &&
            offsetof(R4StaticGlobalsBlock, view_projection) == 160 &&
            sizeof(R4StaticGlobalsBlock) == 496,
        "tree static_globals offsets changed");
    Require(offsetof(TreeConstantsBlock, transform) == 160 &&
            offsetof(TreeConstantsBlock, view_transform) == 208 &&
            offsetof(TreeConstantsBlock, constants) == 256 &&
            offsetof(TreeConstantsBlock, color_scale) == 272 &&
            offsetof(TreeConstantsBlock, color_bias) == 288 &&
            offsetof(TreeConstantsBlock, wind) == 304 &&
            offsetof(TreeConstantsBlock, wave) == 320 &&
            offsetof(TreeConstantsBlock, sun) == 336 &&
            sizeof(TreeConstantsBlock) == 352,
        "tree $Globals offsets changed");
    Require(DeferredStaticResourceBinding::DynamicTransforms == 0 &&
            DeferredStaticResourceBinding::StaticGlobals == 2 &&
            DeferredStaticResourceBinding::BaseSampler == 6 &&
            DeferredStaticResourceBinding::BaseTexture == 7 &&
            DeferredStaticResourceBinding::TreeConstants == 42,
        "tree descriptor contract changed");

    const VertexLayout lod_layout = vertex_lod_layout();
    Require(lod_layout.stride == 76 && lod_layout.attribute_count == 9,
        "R4 LOD impostor vertex layout shape changed");
    const std::array<std::uint32_t, 9> lod_offsets = {
        0, 12, 24, 36, 52, 60, 68, 72, 48};
    for (std::size_t index = 0; index < lod_offsets.size(); ++index)
    {
        Require(lod_layout.attributes[index].offset == lod_offsets[index],
            "R4 LOD reflected input-location mapping changed");
    }

    const float engine_matrix[16] = {
        1.f, 2.f, 3.f, 0.f,
        4.f, 5.f, 6.f, 0.f,
        7.f, 8.f, 9.f, 0.f,
        10.f, 11.f, 12.f, 1.f,
    };
    float packed_matrix[12] = {};
    r4_pack_matrix_3x4(engine_matrix, packed_matrix);
    const float expected_matrix[12] = {
        1.f, 4.f, 7.f, 10.f,
        2.f, 5.f, 8.f, 11.f,
        3.f, 6.f, 9.f, 12.f,
    };
    Require(std::equal(std::begin(packed_matrix), std::end(packed_matrix),
                std::begin(expected_matrix)),
        "R4 tree matrix packing dropped or misplaced translation");

    Require(r4_progressive_lod(1.0f, 1.0f, 0.0f) == 1.0f &&
            r4_progressive_lod(0.0f, 1.0f, 0.0f) == 0.0f &&
            std::abs(r4_progressive_lod(0.25f, 1.0f, 0.0f) -
                0.5f) < 0.0001f,
        "R4 progressive LOD curve changed");
    Require(r4_slide_window_index(1.0f, 4) == 0 &&
            r4_slide_window_index(0.0f, 4) == 3 &&
            r4_slide_window_index(0.5f, 4) == 2,
        "R4 progressive tree slide-window selection changed");
}

void SurfaceMaintenanceDependencyChainSelectionIsDeterministic()
{
    SurfaceMaintenance1ExtensionFacts facts;
    auto availability = surface_maintenance1_availability(facts);
    Require(!availability.khr && !availability.ext,
        "empty instance-extension set exposed a surface-maintenance chain");

    facts.surface_maintenance1_khr = true;
    facts.surface_maintenance1_ext = true;
    availability = surface_maintenance1_availability(facts);
    Require(!availability.khr && !availability.ext,
        "surface maintenance1 was exposed without VK_KHR_get_surface_capabilities2");

    facts.get_surface_capabilities2_khr = true;
    availability = surface_maintenance1_availability(facts);
    Require(availability.khr && availability.ext,
        "both complete instance-side surface-maintenance chains were not preserved");

    facts.surface_maintenance1_khr = false;
    availability = surface_maintenance1_availability(facts);
    Require(!availability.khr && availability.ext,
        "complete EXT surface-maintenance compatibility chain was not preserved");

    facts.surface_maintenance1_ext = false;
    availability = surface_maintenance1_availability(facts);
    Require(!availability.khr && !availability.ext,
        "VK_KHR_get_surface_capabilities2 alone exposed a surface-maintenance chain");
}

void CapabilityContractRejectsEveryMissingRequirement()
{
    const CapabilityFacts supported = SupportedCapability();
    Require(capability_rejections(supported) == 0, "complete XRAY_R5_V1 capability was rejected");
    Require(capability_supported(supported), "complete XRAY_R5_V1 capability is not supported");

    struct Case
    {
        const char* description;
        CapabilityFacts facts;
        CapabilityRejection expected;
    };

    std::vector<Case> cases;
    {
        auto facts = supported;
        facts.api_version = VK_API_VERSION_1_2;
        cases.push_back({"Vulkan 1.2", facts, CapabilityRejection::Vulkan13});
    }
    {
        auto facts = supported;
        facts.swapchain_extension = false;
        cases.push_back({"missing swapchain extension", facts, CapabilityRejection::SwapchainExtension});
    }
    {
        auto facts = supported;
        facts.swapchain_maintenance1_khr_extension = false;
        cases.push_back({"missing swapchain maintenance1 extension", facts,
            CapabilityRejection::SwapchainMaintenance1Extension});
    }
    {
        auto facts = supported;
        facts.swapchain_maintenance1_khr_feature = false;
        cases.push_back({"missing swapchain maintenance1 feature", facts,
            CapabilityRejection::SwapchainMaintenance1Feature});
    }
    {
        auto facts = supported;
        facts.graphics_queue = false;
        cases.push_back({"missing graphics queue", facts, CapabilityRejection::GraphicsQueue});
    }
    {
        auto facts = supported;
        facts.present_queue = false;
        cases.push_back({"missing present queue", facts, CapabilityRejection::PresentQueue});
    }
    {
        auto facts = supported;
        facts.surface_formats = false;
        cases.push_back({"missing surface formats", facts, CapabilityRejection::SurfaceFormats});
    }
    {
        auto facts = supported;
        facts.present_modes = false;
        cases.push_back({"missing present modes", facts, CapabilityRejection::PresentModes});
    }
    {
        auto facts = supported;
        facts.color_attachment = false;
        cases.push_back({"missing color-attachment usage", facts, CapabilityRejection::ColorAttachment});
    }
    {
        auto facts = supported;
        facts.dynamic_rendering = false;
        cases.push_back({"missing Vulkan 1.3 dynamic rendering", facts,
            CapabilityRejection::DynamicRendering});
    }
    {
        auto facts = supported;
        facts.synchronization2 = false;
        cases.push_back({"missing Vulkan 1.3 synchronization2", facts,
            CapabilityRejection::Synchronization2});
    }
    {
        auto facts = supported;
        facts.descriptor_indexing = false;
        cases.push_back({"missing Vulkan 1.2 descriptor indexing", facts,
            CapabilityRejection::DescriptorIndexing});
    }
    {
        auto facts = supported;
        facts.draw_indirect_count = false;
        cases.push_back({"missing Vulkan 1.2 draw indirect count", facts,
            CapabilityRejection::DrawIndirectCount});
    }
    {
        auto facts = supported;
        facts.timeline_semaphore = false;
        cases.push_back({"missing Vulkan 1.2 timeline semaphore", facts,
            CapabilityRejection::TimelineSemaphore});
    }
    {
        auto facts = supported;
        facts.buffer_device_address = false;
        cases.push_back({"missing Vulkan 1.2 buffer device address", facts,
            CapabilityRejection::BufferDeviceAddress});
    }
    {
        auto facts = supported;
        facts.shader_int64 = false;
        cases.push_back({"missing shaderInt64", facts,
            CapabilityRejection::ShaderInt64});
    }

    for (const Case& test : cases)
    {
        const CapabilityRejections actual = capability_rejections(test.facts);
        Require(actual == Rejection(test.expected), std::string(test.description) + ": wrong rejection mask");
        Require(!capability_supported(test.facts), std::string(test.description) + ": capability was accepted");
    }

    auto multiple = supported;
    multiple.api_version = VK_API_VERSION_1_0;
    multiple.swapchain_extension = false;
    multiple.swapchain_maintenance1_khr_extension = false;
    multiple.swapchain_maintenance1_khr_feature = false;
    multiple.color_attachment = false;
    multiple.dynamic_rendering = false;
    multiple.synchronization2 = false;
    multiple.descriptor_indexing = false;
    multiple.draw_indirect_count = false;
    multiple.timeline_semaphore = false;
    multiple.buffer_device_address = false;
    multiple.shader_int64 = false;
    const CapabilityRejections expected = Rejection(CapabilityRejection::Vulkan13) |
        Rejection(CapabilityRejection::SwapchainExtension) |
        Rejection(CapabilityRejection::SwapchainMaintenance1Extension) |
        Rejection(CapabilityRejection::ColorAttachment) |
        Rejection(CapabilityRejection::DynamicRendering) |
        Rejection(CapabilityRejection::Synchronization2) |
        Rejection(CapabilityRejection::DescriptorIndexing) |
        Rejection(CapabilityRejection::DrawIndirectCount) |
        Rejection(CapabilityRejection::TimelineSemaphore) |
        Rejection(CapabilityRejection::BufferDeviceAddress) |
        Rejection(CapabilityRejection::ShaderInt64);
    Require(capability_rejections(multiple) == expected, "multiple XRAY_R5_V1 failures were not accumulated");

    Require(choose_swapchain_maintenance1_flavor(supported) == SwapchainMaintenance1Flavor::Khr,
        "KHR swapchain maintenance1 path was not selected");
    auto ext_only = supported;
    ext_only.swapchain_maintenance1_khr_extension = false;
    ext_only.swapchain_maintenance1_khr_feature = false;
    ext_only.swapchain_maintenance1_ext_extension = true;
    ext_only.swapchain_maintenance1_ext_feature = true;
    Require(capability_supported(ext_only),
        "both instance chains with an EXT-only device did not preserve the EXT fallback");
    Require(choose_swapchain_maintenance1_flavor(ext_only) == SwapchainMaintenance1Flavor::Ext,
        "EXT swapchain maintenance1 compatibility path was not selected");

    auto both = ext_only;
    both.swapchain_maintenance1_khr_extension = true;
    both.swapchain_maintenance1_khr_feature = true;
    Require(choose_swapchain_maintenance1_flavor(both) == SwapchainMaintenance1Flavor::Khr,
        "KHR swapchain maintenance1 path was not preferred when both device flavors were complete");

    auto cross_matched = supported;
    cross_matched.swapchain_maintenance1_khr_feature = false;
    cross_matched.swapchain_maintenance1_ext_feature = true;
    Require(choose_swapchain_maintenance1_flavor(cross_matched) == SwapchainMaintenance1Flavor::None,
        "KHR extension was cross-matched with an EXT feature");
    Require(!capability_supported(cross_matched),
        "cross-matched swapchain maintenance1 extension and feature were accepted");

    auto split_queues = supported;
    split_queues.unified_graphics_present_queue = false;
    Require(capability_supported(split_queues), "split graphics/present queues must remain supported");
}

void CapabilityRankingIsDeterministic()
{
    const CapabilityFacts baseline = SupportedCapability("baseline");
    const CapabilityRank rank = rank_capabilities(baseline);
    Require(rank.supported, "supported device rank lost support state");
    Require(rank.device_type_score == 5, "discrete device rank score changed");
    Require(rank.unified_queue_score == 1, "unified queue rank score changed");
    Require(rank.api_version == baseline.api_version, "API version rank changed");
    Require(rank.max_image_dimension_2d == baseline.max_image_dimension_2d, "image limit rank changed");

    auto unsupported_discrete = baseline;
    unsupported_discrete.swapchain_extension = false;
    auto supported_cpu = baseline;
    supported_cpu.device_type = VK_PHYSICAL_DEVICE_TYPE_CPU;
    Require(better_capabilities(supported_cpu, unsupported_discrete),
        "support must outrank a preferred device type");

    auto integrated = baseline;
    integrated.device_type = VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
    Require(better_capabilities(baseline, integrated), "discrete GPU must outrank integrated GPU");

    auto split = baseline;
    split.unified_graphics_present_queue = false;
    Require(better_capabilities(baseline, split), "unified queue must outrank split queues");

    auto older_api = baseline;
    older_api.api_version = VK_API_VERSION_1_3;
    auto newer_api = older_api;
    newer_api.api_version = VK_API_VERSION_1_4;
    Require(better_capabilities(newer_api, older_api), "newer Vulkan API must win an otherwise tied rank");

    auto smaller_limit = baseline;
    smaller_limit.max_image_dimension_2d = 4096;
    Require(better_capabilities(baseline, smaller_limit), "larger image limit must win an otherwise tied rank");

    auto lower_uuid = baseline;
    auto higher_uuid = baseline;
    lower_uuid.device_uuid.fill(0x10);
    higher_uuid.device_uuid.fill(0x20);
    Require(better_capabilities(lower_uuid, higher_uuid), "lexicographically lower UUID must break rank ties");

    auto alpha_name = baseline;
    auto beta_name = baseline;
    alpha_name.device_name = "Alpha";
    beta_name.device_name = "Beta";
    Require(better_capabilities(alpha_name, beta_name), "lexicographically lower name must break UUID ties");
    Require(!better_capabilities(alpha_name, alpha_name), "an identical capability must not outrank itself");

    std::vector<CapabilityFacts> candidates = {unsupported_discrete, split, integrated, baseline};
    Require(select_best_capability(candidates) == 3, "best supported capability index was not selected");

    candidates = {unsupported_discrete};
    Require(select_best_capability(candidates) == candidates.size(), "all-unsupported capability list selected a device");
    candidates.clear();
    Require(select_best_capability(candidates) == candidates.size(), "empty capability list selected a device");
}

VkSurfaceCapabilitiesKHR VariableExtentCapabilities()
{
    VkSurfaceCapabilitiesKHR capabilities = {};
    capabilities.currentExtent = {
        std::numeric_limits<std::uint32_t>::max(),
        std::numeric_limits<std::uint32_t>::max(),
    };
    capabilities.minImageExtent = {320, 200};
    capabilities.maxImageExtent = {1920, 1080};
    return capabilities;
}

void BaseSamplerAnisotropyMatchesR4AndDeviceLimits()
{
    Require(select_base_sampler_anisotropy(false, 16.0f) == 1.0f,
        "unsupported sampler anisotropy did not fall back to linear filtering");
    Require(select_base_sampler_anisotropy(true, 16.0f) == 8.0f,
        "R4's default 8x base-sampler anisotropy was not selected");
    Require(select_base_sampler_anisotropy(true, 4.0f) == 4.0f,
        "base-sampler anisotropy exceeded the device limit");
    Require(select_base_sampler_anisotropy(true, 16.0f, 2.0f) == 2.0f,
        "an explicit lower anisotropy request was not preserved");
    Require(select_base_sampler_anisotropy(true, 0.0f) == 1.0f,
        "invalid device anisotropy limit did not clamp to one");
    // The last digit is the first kind: details, bumps, fine bumps, masks, cutouts.
    static_assert(r5_map_filters(0) == R5MapFilters{});
    static_assert(r5_map_filters(73) == R5MapFilters{{{1.f}, {1.f, true, true}, {}, {}, {}}});
    static_assert(r5_map_filters(20'004) == R5MapFilters{{{4.f, true}, {}, {}, {}, {2.f}}});
}

void ExtentSelectionHonorsSurfaceRules()
{
    auto capabilities = VariableExtentCapabilities();
    VkExtent2D extent = choose_extent(capabilities, {1280, 720});
    Require(extent.width == 1280 && extent.height == 720, "variable extent changed an in-range pixel size");

    extent = choose_extent(capabilities, {1, 4096});
    Require(extent.width == 320 && extent.height == 1080, "variable extent did not clamp each dimension");

    capabilities.currentExtent = {800, 600};
    extent = choose_extent(capabilities, {1280, 720});
    Require(extent.width == 800 && extent.height == 600, "fixed surface extent did not override window pixels");
}

void SurfaceFormatAndPresentModeSelectionAreStable()
{
    const VkSurfaceFormatKHR empty = choose_surface_format({});
    Require(empty.format == VK_FORMAT_UNDEFINED && empty.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        "empty format fallback changed");

    const VkSurfaceFormatKHR undefined = choose_surface_format({
        {VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT},
    });
    Require(undefined.format == VK_FORMAT_B8G8R8A8_UNORM &&
            undefined.colorSpace == VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT,
        "single undefined format did not select BGRA8 UNORM while preserving color space");

    const VkSurfaceFormatKHR encoding = {VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    const VkSurfaceFormatKHR plain = {VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    const VkSurfaceFormatKHR selected = choose_surface_format({encoding, plain});
    Require(selected.format == plain.format && selected.colorSpace == plain.colorSpace,
        "a UNORM surface format was not preferred over an sRGB one");

    const VkSurfaceFormatKHR wide = {VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_DISPLAY_P3_NONLINEAR_EXT};
    const VkSurfaceFormatKHR standard = choose_surface_format({wide, encoding});
    Require(standard.format == encoding.format && standard.colorSpace == encoding.colorSpace,
        "a standard sRGB surface was not preferred over another color space");

    const VkSurfaceFormatKHR fallback = choose_surface_format({wide});
    Require(fallback.format == wide.format && fallback.colorSpace == wide.colorSpace,
        "format fallback did not preserve the first advertised pair");

    Require(choose_present_mode({VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_FIFO_KHR}) ==
            VK_PRESENT_MODE_FIFO_KHR,
        "FIFO present mode was not preferred");
    Require(choose_present_mode({VK_PRESENT_MODE_MAILBOX_KHR}) == VK_PRESENT_MODE_MAILBOX_KHR,
        "single advertised present mode was not preserved");
    Require(choose_present_mode({}) == VK_PRESENT_MODE_FIFO_KHR, "empty present-mode fallback is not FIFO");
    Require(choose_present_mode({VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR,
            VK_PRESENT_MODE_MAILBOX_KHR}, false) == VK_PRESENT_MODE_MAILBOX_KHR &&
        choose_present_mode({VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}, false) ==
            VK_PRESENT_MODE_IMMEDIATE_KHR &&
        choose_present_mode({VK_PRESENT_MODE_FIFO_KHR}, false) == VK_PRESENT_MODE_FIFO_KHR,
        "disabled v-sync did not prefer mailbox, then immediate, then FIFO");
}

void UiTopologyClassesPreserveVulkanPortability()
{
    Require(ui_topology_class(UiTopology::TriangleList) ==
                UiTopologyClass::Triangle &&
            ui_topology_class(UiTopology::TriangleStrip) ==
                UiTopologyClass::Triangle,
        "triangle UI topologies did not share one Vulkan topology class");
    Require(ui_topology_class(UiTopology::LineList) ==
                UiTopologyClass::Line &&
            ui_topology_class(UiTopology::LineStrip) ==
                UiTopologyClass::Line,
        "line UI topologies did not share one Vulkan topology class");
    Require(ui_topology_class_index(UiTopology::TriangleList) == 0 &&
            ui_topology_class_index(UiTopology::TriangleStrip) == 0 &&
            ui_topology_class_index(UiTopology::LineList) == 1 &&
            ui_topology_class_index(UiTopology::LineStrip) == 1,
        "UI topology-class pipeline slots changed");
    Require(ui_topology_class_index(static_cast<UiTopology>(255)) ==
                std::numeric_limits<std::size_t>::max(),
        "invalid UI topology selected a Vulkan pipeline class");
    Require(canonical_ui_topology(UiTopologyClass::Triangle) ==
                UiTopology::TriangleList &&
            canonical_ui_topology(UiTopologyClass::Line) ==
                UiTopology::LineList,
        "UI topology-class canonical pipeline topology changed");
}

void ImageCountAndCompositeAlphaSelectionRespectCapabilities()
{
    VkSurfaceCapabilitiesKHR capabilities = {};
    capabilities.minImageCount = 2;
    capabilities.maxImageCount = 0;
    Require(choose_image_count(capabilities) == 3, "unbounded image count did not request min plus one");

    capabilities.maxImageCount = 2;
    Require(choose_image_count(capabilities) == 2, "image count exceeded the surface maximum");

    capabilities.minImageCount = std::numeric_limits<std::uint32_t>::max();
    capabilities.maxImageCount = 0;
    Require(choose_image_count(capabilities) == capabilities.minImageCount,
        "image-count overflow did not saturate to the surface minimum");

    capabilities = {};
    capabilities.supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR |
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR |
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR |
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    Require(choose_composite_alpha(capabilities) == VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        "opaque composite alpha was not preferred");

    capabilities.supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR |
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR |
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    Require(choose_composite_alpha(capabilities) == VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        "pre-multiplied composite alpha priority changed");

    capabilities.supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR |
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
    Require(choose_composite_alpha(capabilities) == VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        "post-multiplied composite alpha priority changed");

    capabilities.supportedCompositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    Require(choose_composite_alpha(capabilities) == VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
        "inherit composite alpha was not selected when it was the sole mode");

    capabilities.supportedCompositeAlpha = 0;
    Require(choose_composite_alpha(capabilities) == VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        "empty composite-alpha fallback changed");
}

void SuspendedSurfaceAndResultClassificationsAreExplicit()
{
    Require(!surface_suspended({{1, 1}, false}), "nonzero visible surface was suspended");
    Require(surface_suspended({{1, 1}, true}), "minimized surface was not suspended");
    Require(surface_suspended({{0, 1}, false}), "zero-width surface was not suspended");
    Require(surface_suspended({{1, 0}, false}), "zero-height surface was not suspended");
    Require(surface_suspended({{0, 0}, false}), "zero-size surface was not suspended");

    for (VkResult result : {VK_SUCCESS})
    {
        Require(classify_acquire_result(result) == ResultClass::Success, "acquire success was misclassified");
        Require(classify_present_result(result) == ResultClass::Success, "present success was misclassified");
    }
    for (VkResult result : {VK_SUBOPTIMAL_KHR, VK_ERROR_OUT_OF_DATE_KHR, VK_ERROR_SURFACE_LOST_KHR})
    {
        Require(classify_acquire_result(result) == ResultClass::Recoverable,
            "recoverable acquire result was misclassified");
        Require(classify_present_result(result) == ResultClass::Recoverable,
            "recoverable present result was misclassified");
    }
    for (VkResult result : {VK_NOT_READY, VK_TIMEOUT, VK_ERROR_DEVICE_LOST})
    {
        Require(classify_acquire_result(result) == ResultClass::Fatal, "fatal acquire result was misclassified");
        Require(classify_present_result(result) == ResultClass::Fatal, "fatal present result was misclassified");
    }

    for (VkResult result : {VK_SUCCESS, VK_SUBOPTIMAL_KHR})
    {
        Require(present_result_enqueued(result), "guaranteed-enqueued present result lost its pending fence");
    }
    for (VkResult result : {VK_ERROR_OUT_OF_DATE_KHR, VK_ERROR_SURFACE_LOST_KHR,
             VK_ERROR_OUT_OF_HOST_MEMORY, VK_ERROR_OUT_OF_DEVICE_MEMORY,
             VK_ERROR_DEVICE_LOST, VK_ERROR_UNKNOWN})
    {
        Require(!present_result_enqueued(result), "uncertain present result incorrectly claimed a pending fence");
    }
}

void TimestampsSurviveTheEndOfTheClock()
{
    Require(elapsed_timestamp(100, 150, 64) == 50, "elapsed timestamp is wrong");
    Require(elapsed_timestamp((1ULL << 36) - 10, 40, 36) == 50,
        "a clock that started again gives a wrong duration");
    Require(elapsed_timestamp(~0ULL, 1, 64) == 2,
        "a clock with all bits gives a wrong duration after its end");
    // The second pass is read at 10, while the first one works until 40.
    Require(own_timestamp(10, 45, 40, 64) == 5, "a pass counts the work of the one before it");
    Require(own_timestamp(50, 60, 40, 64) == 10, "a pass counts the time before its begin");
    constexpr std::uint64_t Last = (1ULL << 36) - 1;
    Require(own_timestamp(Last - 9, 20, 5, 36) == 15 && own_timestamp(Last - 9, 20, Last - 19, 36) == 30,
        "a clock that started again gives a wrong time of a pass");
}

void FrameStatisticsPublishLatestSampleAndExposeStableStageNames()
{
    FrameStatisticsMetric metric;
    update_frame_statistics_metric(metric, 2.0);
    Require(metric.available && metric.samples == 1 && metric.milliseconds == 2.0,
        "first R5 frame-statistics sample was not published directly");

    update_frame_statistics_metric(metric, 1.0);
    Require(metric.samples == 2 && metric.milliseconds == 1.0,
        "live R5 frame statistics retained an older sample");

    update_frame_statistics_metric(metric, 3.0);
    Require(metric.samples == 3 && metric.milliseconds == 3.0,
        "R5 frame-statistics spike was not visible immediately");

    update_frame_statistics_metric(metric, 1.0);
    Require(metric.milliseconds == 1.0,
        "live R5 frame statistics decayed instead of publishing the latest frame");

    for (std::size_t index = 0;
         index < static_cast<std::size_t>(FrameProfileStage::Count); ++index)
    {
        Require(std::string(frame_profile_stage_name(
                    static_cast<FrameProfileStage>(index))) != "unknown",
            "R5 frame-statistics stage lost its display name");
    }
}

void LegacyDdsMipTailCompletesDeclaredPartialChain()
{
    constexpr std::size_t complete_bc1_size = 699192;
    std::vector<std::byte> bytes(complete_bc1_size);
    const auto write_u32 = [&](std::size_t offset, std::uint32_t value)
    {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    };
    write_u32(0, 0x20534444u); // "DDS "
    write_u32(4, 124u);
    write_u32(12, 1024u);
    write_u32(16, 1024u);
    write_u32(28, 8u);
    write_u32(76, 32u);
    write_u32(80, 4u);
    write_u32(84, 0x31545844u); // "DXT1"

    const DdsParseResult parsed = parse_dds(bytes.data(), bytes.size());
    Require(parsed && parsed.info.mip_levels == 11u &&
            parsed.subresources.size() == 11u &&
            parsed.payload_size == complete_bc1_size - 128u,
        "legacy DDS full mip tail was not recovered from its partial header count");
    Require(parsed.info.format == TextureFormat::Bc1Unorm && !parsed.info.srgb,
        "R4 samples color textures as stored, without sRGB decoding");

    bytes.push_back(std::byte{});
    const DdsParseResult longer = parse_dds(bytes.data(), bytes.size());
    Require(longer && longer.info.mip_levels == 8u && longer.subresources.size() == 8u &&
            longer.payload_size < parsed.payload_size,
        "other data behind the pixels was refused or became a mip tail");
    bytes.resize(longer.payload_size + 127u);
    Require(parse_dds(bytes.data(), bytes.size()).failure == DdsFailure::TruncatedPayload,
        "a file with missing pixels was accepted");
}

// The drops on wet surfaces: water_sbumpvolume.dds has 16 slices.
void VolumeSlicesBecomeLayers()
{
    constexpr std::size_t slice = 256 * 256;
    std::vector<std::byte> bytes(128 + 16 * slice);
    const auto write = [&](std::size_t offset, std::uint32_t value)
    { std::memcpy(bytes.data() + offset, &value, sizeof(value)); };
    write(0, 0x20534444u); // "DDS "
    write(4, 124u);
    write(12, 256u);
    write(16, 256u);
    write(24, 16u);
    write(76, 32u);
    write(80, 4u);
    write(84, 0x35545844u); // "DXT5"
    write(112, 0x00200000u); // DDSCAPS2_VOLUME
    const DdsParseResult parsed = parse_dds(bytes.data(), bytes.size());
    Require(parsed && parsed.info.array_layers == 16u && parsed.info.mip_levels == 1u &&
            !parsed.info.cube && parsed.subresources.size() == 16u &&
            parsed.subresources[3].array_layer == 3u &&
            parsed.subresources[3].data_offset == 3 * slice,
        "the slices of a volume did not become layers");

    write(28, 5u);
    Require(parse_dds(bytes.data(), bytes.size()).failure == DdsFailure::UnsupportedDimension,
        "a volume with mips was accepted, although its smaller mips have fewer slices");
}

void SavePicturesComeFromFramesWithoutTheMenu()
{
    Require(R5FrameContents{.game = true}.only_the_game(), "a frame of the game was refused");
    // The save window of the main menu draws over the game.
    Require(!R5FrameContents{.game = true, .main_menu = true}.only_the_game(),
        "a window of the main menu got into the picture");
    Require(!R5FrameContents{.main_menu = true}.only_the_game() &&
            !R5FrameContents{.game = true, .console = true}.only_the_game() &&
            !R5FrameContents{.game = true, .loading = true}.only_the_game() &&
            !R5FrameContents{}.only_the_game(),
        "a frame with more than the game became the picture");
}

void SavePictureIsAveragedAndReadBack()
{
    constexpr std::uint32_t size = R5SavePicture::Size;
    for (const ScreenshotPixelFormat format : {ScreenshotPixelFormat::Bgra8, ScreenshotPixelFormat::Rgba8})
    {
        ScreenshotImage picture = {{size, size}, format, std::vector<std::uint8_t>(std::size_t{size} * size * 4)};
        const bool bgra = format == ScreenshotPixelFormat::Bgra8;
        for (std::size_t index = 0; index != std::size_t{size} * size; ++index)
        {
            const std::uint32_t x = index % size, y = index / size;
            std::uint8_t* pixel = picture.pixels.data() + index * 4;
            pixel[bgra ? 2 : 0] = x % 2 != 0 ? 200 : 100; // red
            pixel[1] = static_cast<std::uint8_t>(y / 4); // green
            pixel[bgra ? 0 : 2] = static_cast<std::uint8_t>(x / 4); // blue
        }
        const std::vector<std::byte> file = make_save_picture_file(picture);
        const DdsParseResult parsed = parse_dds(file.data(), file.size());
        Require(parsed && parsed.info.format == TextureFormat::Bgra8Unorm && parsed.info.width == 128 &&
                parsed.info.height == 128 && parsed.info.mip_levels == 1 && !parsed.info.cube,
            "the file of a saved game cannot be read back");
        const auto channel = [&](std::uint32_t x, std::uint32_t y, std::size_t index)
        { return std::to_integer<int>(parsed.payload[(std::size_t{y} * 128 + x) * 4 + index]); };
        Require(channel(5, 90, 0) == 5 && channel(5, 90, 1) == 90 && channel(5, 90, 2) == 150 &&
                channel(127, 0, 0) == 127 && channel(127, 0, 1) == 0 && channel(127, 0, 3) == 255,
            "the picture of a saved game has wrong pixels");
    }
    Require(make_save_picture_file({}).empty(), "a file was made without a picture");
}

// The lookup tables of SMAA, the color maps of the screen effects and the pictures
// of the encyclopedia use these.
void OldDdsPixelsBecome32Bit()
{
    const auto file = [](std::uint32_t flags, std::array<std::uint32_t, 4> bits_and_masks,
                          std::initializer_list<int> pixels, std::uint32_t alpha = 0) {
        std::vector<std::byte> bytes(128);
        const auto write = [&](std::size_t offset, std::uint32_t value)
        { std::memcpy(bytes.data() + offset, &value, sizeof(value)); };
        write(0, 0x20534444u); // "DDS "
        write(4, 124u);
        write(12, 1u);
        write(16, 2u);
        write(76, 32u);
        write(80, flags);
        for (std::size_t index = 0; index != bits_and_masks.size(); ++index)
            write(88 + index * 4, bits_and_masks[index]);
        write(104, alpha);
        for (const int pixel : pixels)
            bytes.push_back(static_cast<std::byte>(pixel));
        return bytes;
    };
    const auto expands_to = [](std::vector<std::byte> bytes, std::array<int, 8> expected) {
        std::vector<std::byte> expanded;
        const DdsParseResult parsed = parse_dds_file(bytes, expanded);
        return parsed && parsed.info.format == TextureFormat::Bgra8Unorm &&
            parsed.info.width == 2 && parsed.payload_size == expected.size() &&
            std::ranges::equal(std::span(parsed.payload, parsed.payload_size), expected, {},
                [](std::byte value) { return std::to_integer<int>(value); });
    };
    Require(expands_to(file(0x40u, {24, 0xff0000, 0xff00, 0xff}, {1, 2, 3, 4, 5, 6}),
                {1, 2, 3, 255, 4, 5, 6, 255}),
        "24-bit RGB was not expanded");
    Require(expands_to(file(0x20000u, {8, 0xff, 0, 0}, {7, 8}), {7, 7, 7, 255, 8, 8, 8, 255}),
        "8-bit gray was not expanded");
    // Pure red, then half green with full blue.
    Require(expands_to(file(0x40u, {16, 0xf800, 0x07e0, 0x001f}, {0x00, 0xf8, 0x1f, 0x04}),
                {0, 0, 255, 255, 255, 130, 0, 255}),
        "16-bit RGB was not expanded");
    Require(expands_to(file(0x40u, {32, 0xff0000, 0xff00, 0xff}, {1, 2, 3, 0, 4, 5, 6, 0}),
                {1, 2, 3, 255, 4, 5, 6, 255}),
        "32-bit RGB without alpha is not opaque");
    Require(expands_to(file(0x20001u, {16, 0xff, 0, 0}, {7, 1, 8, 2}, 0xff00),
                {7, 7, 7, 1, 8, 8, 8, 2}),
        "8-bit gray with alpha was not expanded");
    Require(expands_to(file(0x40u, {24, 0xff0000, 0xff00, 0xff}, {1, 2, 3, 4, 5, 6, 9, 9}),
                {1, 2, 3, 255, 4, 5, 6, 255}),
        "data behind the pixels was not ignored");
    std::vector<std::byte> other =
        file(0x41u, {32, 0xff0000, 0xff00, 0xff}, {1, 2, 3, 4, 5, 6, 7, 8}, 0xff000000);
    std::vector<std::byte> expanded;
    const DdsParseResult parsed = parse_dds_file(other, expanded);
    Require(static_cast<bool>(parsed), "a 32-bit file was refused");
    Require(expanded.empty() && parsed.payload == other.data() + 128, "a 32-bit file was copied");
}
} // namespace r5_vulkan_core_tests

int R5VulkanCoreTests(int, char**)
{
    using namespace r5_vulkan_core_tests;

    RenderGraphLayoutPublicationRequiresADeviceFrameBoundary();
    PipelineCacheFileIsAcceptedOnlyByItsDriver();
    DeferredStaticContractMatchesReflectedR4Abi();
    TreeContractMatchesReflectedR4Abi();
    SurfaceMaintenanceDependencyChainSelectionIsDeterministic();
    CapabilityContractRejectsEveryMissingRequirement();
    CapabilityRankingIsDeterministic();
    BaseSamplerAnisotropyMatchesR4AndDeviceLimits();
    ExtentSelectionHonorsSurfaceRules();
    SurfaceFormatAndPresentModeSelectionAreStable();
    UiTopologyClassesPreserveVulkanPortability();
    ImageCountAndCompositeAlphaSelectionRespectCapabilities();
    SuspendedSurfaceAndResultClassificationsAreExplicit();
    TimestampsSurviveTheEndOfTheClock();
    FrameStatisticsPublishLatestSampleAndExposeStableStageNames();
    LegacyDdsMipTailCompletesDeclaredPartialChain();
    OldDdsPixelsBecome32Bit();
    VolumeSlicesBecomeLayers();
    SavePicturesComeFromFramesWithoutTheMenu();
    SavePictureIsAveragedAndReadBack();
    return EXIT_SUCCESS;
}
