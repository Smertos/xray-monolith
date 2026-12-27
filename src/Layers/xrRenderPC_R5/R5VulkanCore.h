#pragma once

#include "R5CanonicalGeometryArena.h"
#include "R5DrawPacket.h"
#include "R5FrameResources.h"
#include "R5GameplayScene.h"
#include "R5RenderGraphExecution.h"
#include "R5SampledImageStreaming.h"
#include "R5SavePicture.h"
#include "R5ShaderProgramProvider.h"
#include "R5VulkanMemory.h"

#include <vulkan/vulkan.h>

#if !defined(VK_VERSION_1_4) || !defined(VK_HEADER_VERSION) || VK_HEADER_VERSION < 321
#error "XRAY R5 requires Vulkan headers 1.4.321 or newer"
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <condition_variable>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace xray::render::r5
{
struct R5RenderGraphLayoutPlan;
struct R5RenderGraphResourcePlan;
struct R5RenderGraphSynchronizationPlan;
struct R5RenderGraphRenderingPlan;
struct R5RenderGraphVulkanLayoutGeneration;
class R5RenderGraphVulkanLayoutOwner;
class R5ShaderCacheStorage;

class VulkanSurfaceProvider
{
public:
    virtual ~VulkanSurfaceProvider() = default;
    virtual PFN_vkGetInstanceProcAddr get_instance_proc_addr() noexcept = 0;
    virtual bool required_instance_extensions(std::vector<const char*>& extensions) noexcept = 0;
    virtual bool create_surface(VkInstance instance, VkSurfaceKHR& surface) noexcept = 0;
    virtual void destroy_surface(VkInstance instance, VkSurfaceKHR surface) noexcept = 0;
    virtual const char* error_string() const noexcept = 0;
};

enum class DiagnosticSeverity : std::uint8_t { Info, Warning, Error };
struct Diagnostic
{
    DiagnosticSeverity severity = DiagnosticSeverity::Info;
    const char* operation = nullptr;
    const char* message = nullptr;
    VkResult result = VK_SUCCESS;
};
using DiagnosticCallback = void (*)(const Diagnostic& diagnostic, void* user) noexcept;

struct PixelExtent { std::uint32_t width = 0; std::uint32_t height = 0; };
struct FrameWindowState { PixelExtent pixel_extent; bool minimized = false; bool vsync = true; };
enum class Status : std::uint8_t { Success, Skipped, SwapchainRecreated, Fatal };
constexpr bool is_fatal(Status status) noexcept { return status == Status::Fatal; }
enum class ScreenshotPixelFormat : std::uint8_t { Rgba8, Bgra8 };
enum class ScreenshotReadbackResult : std::uint8_t { None, Captured, Failed };
// The push constants of the shaders that write the swapchain, see
// common/present.hlsl.
struct OutputCorrection
{
    float gamma = 1.f;
    float brightness = 1.f;
    float contrast = 1.f;
    bool operator==(const OutputCorrection&) const = default;
};
struct ScreenshotImage
{
    PixelExtent extent;
    ScreenshotPixelFormat format = ScreenshotPixelFormat::Rgba8;
    std::vector<std::uint8_t> pixels;
    // What the pixels contain.
    OutputCorrection correction;
};
// R4 corrects the picture behind the frame buffer, so its files do not contain
// the correction. Colors that it clipped stay clipped.
void remove_output_correction(ScreenshotImage& image);

enum class FrameProfileStage : std::uint8_t
{
    FrameFenceWait,
    AcquireImage,
    PresentFenceWait,
    ImageFenceWait,
    CommandBufferBegin,
    ScenePublish,
    SceneUpload,
    SceneScan,
    SceneCacheBuild,
    SceneBufferPrepare,
    SceneBufferCopy,
    SceneDescriptors,
    GraphSetup,
    GraphRecord,
    CommandBufferEnd,
    QueueSubmit,
    QueuePresent,
    Count,
};

struct FrameStatisticsMetric
{
    double milliseconds = 0.0;
    std::uint64_t samples = 0;
    bool available = false;
};

struct FrameStatisticsNode
{
    std::string name;
    FrameStatisticsMetric cpu;
    FrameStatisticsMetric gpu;
    bool active = false;
};

struct FrameStatisticsSnapshot
{
    std::array<FrameStatisticsMetric,
        static_cast<std::size_t>(FrameProfileStage::Count)> cpu = {};
    std::vector<FrameStatisticsNode> nodes;
    std::uint64_t completed_frames = 0;
};

const char* frame_profile_stage_name(FrameProfileStage stage) noexcept;

namespace detail
{
void update_frame_statistics_metric(
    FrameStatisticsMetric& metric, double milliseconds) noexcept;
enum class CapabilityRejection : std::uint32_t
{
    None = 0, Vulkan13 = 1u << 0, SwapchainExtension = 1u << 1, GraphicsQueue = 1u << 2,
    PresentQueue = 1u << 3, SurfaceFormats = 1u << 4, PresentModes = 1u << 5,
    ColorAttachment = 1u << 6, SwapchainMaintenance1Extension = 1u << 7,
    SwapchainMaintenance1Feature = 1u << 8,
    DynamicRendering = 1u << 9, Synchronization2 = 1u << 10,
    DescriptorIndexing = 1u << 11,
    DrawIndirectCount = 1u << 12, TimelineSemaphore = 1u << 13,
    BufferDeviceAddress = 1u << 14,
    ShaderInt64 = 1u << 15,
};
using CapabilityRejections = std::uint32_t;
enum class SwapchainMaintenance1Flavor : std::uint8_t { None, Khr, Ext };
struct SurfaceMaintenance1ExtensionFacts
{
    bool get_surface_capabilities2_khr = false;
    bool surface_maintenance1_khr = false;
    bool surface_maintenance1_ext = false;
};
struct SurfaceMaintenance1Availability { bool khr = false; bool ext = false; };
struct CapabilityFacts
{
    std::uint32_t api_version = VK_API_VERSION_1_0;
    VkPhysicalDeviceType device_type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    std::uint32_t max_image_dimension_2d = 0;
    bool swapchain_extension = false;
    bool swapchain_maintenance1_khr_extension = false;
    bool swapchain_maintenance1_ext_extension = false;
    bool swapchain_maintenance1_khr_feature = false;
    bool swapchain_maintenance1_ext_feature = false;
    bool graphics_queue = false;
    bool present_queue = false;
    bool unified_graphics_present_queue = false;
    bool surface_formats = false;
    bool present_modes = false;
    bool color_attachment = false;
    bool dynamic_rendering = false;
    bool synchronization2 = false;
    bool descriptor_indexing = false;
    bool draw_indirect_count = false;
    bool timeline_semaphore = false;
    bool buffer_device_address = false;
    bool shader_int64 = false;
    std::array<std::uint8_t, VK_UUID_SIZE> device_uuid = {};
    std::string device_name;
};
struct CapabilityRank
{
    bool supported = false;
    std::uint32_t device_type_score = 0;
    std::uint32_t unified_queue_score = 0;
    std::uint32_t api_version = 0;
    std::uint32_t max_image_dimension_2d = 0;
};
SurfaceMaintenance1Availability surface_maintenance1_availability(
    const SurfaceMaintenance1ExtensionFacts& facts) noexcept;
SwapchainMaintenance1Flavor choose_swapchain_maintenance1_flavor(const CapabilityFacts& facts) noexcept;
CapabilityRejections capability_rejections(const CapabilityFacts& facts) noexcept;
bool capability_supported(const CapabilityFacts& facts) noexcept;
CapabilityRank rank_capabilities(const CapabilityFacts& facts) noexcept;
bool better_capabilities(const CapabilityFacts& candidate, const CapabilityFacts& incumbent) noexcept;
std::size_t select_best_capability(const std::vector<CapabilityFacts>& candidates) noexcept;
float select_base_sampler_anisotropy(
    bool supported, float device_limit, float requested = 8.0f) noexcept;
bool surface_suspended(const FrameWindowState& state) noexcept;
VkExtent2D choose_extent(const VkSurfaceCapabilitiesKHR& capabilities, PixelExtent pixels) noexcept;
VkSurfaceFormatKHR choose_surface_format(const std::vector<VkSurfaceFormatKHR>& formats) noexcept;
VkPresentModeKHR choose_present_mode(
    const std::vector<VkPresentModeKHR>& modes, bool vsync = true) noexcept;
std::uint32_t choose_image_count(const VkSurfaceCapabilitiesKHR& capabilities) noexcept;
VkCompositeAlphaFlagBitsKHR choose_composite_alpha(const VkSurfaceCapabilitiesKHR& capabilities) noexcept;
enum class UiTopologyClass : std::uint8_t { Triangle, Line };
UiTopologyClass ui_topology_class(UiTopology topology) noexcept;
std::size_t ui_topology_class_index(UiTopology topology) noexcept;
UiTopology canonical_ui_topology(UiTopologyClass topology_class) noexcept;
enum class R4TreeVertexFamily : std::uint8_t { Wind, Static };
enum class R4TreeFragmentFamily : std::uint8_t { Opaque, AlphaTest };
struct R4TreePipelineContract
{
    R4TreeVertexFamily vertex = R4TreeVertexFamily::Wind;
    R4TreeFragmentFamily fragment = R4TreeFragmentFamily::Opaque;
    bool color_blend = false;
};
bool r4_tree_pipeline_contract(R4MaterialRecipe recipe,
    R4TreePipelineContract& contract) noexcept;
enum class ResultClass : std::uint8_t { Success, Recoverable, Fatal };
ResultClass classify_acquire_result(VkResult result) noexcept;
ResultClass classify_present_result(VkResult result) noexcept;
bool present_result_enqueued(VkResult result) noexcept;
} // namespace detail

class VulkanCore final
{
public:
    static constexpr std::uint32_t FramesInFlight = 2;

    explicit VulkanCore(VulkanSurfaceProvider& surface_provider,
        DiagnosticCallback diagnostic_callback = nullptr, void* diagnostic_user = nullptr,
        R5ShaderProgramProvider* shader_program_provider = nullptr,
        bool request_validation = false,
        R5ShaderCacheStorage* pipeline_cache_storage = nullptr) noexcept;
    ~VulkanCore();
    VulkanCore(const VulkanCore&) = delete;
    VulkanCore& operator=(const VulkanCore&) = delete;

    Status initialize(const FrameWindowState& state) noexcept;
    // Returns SwapchainRecreated without acquiring an image while the active
    // render graph is sized for another swapchain. Restage the graph, then retry.
    Status begin_frame(const FrameWindowState& state) noexcept;
    Status end_frame() noexcept;
    // Drops the frame's recorded content. end_frame() then presents a cleared
    // image, so a rejected frame does not cost the device. Returns Fatal only if
    // the core already failed.
    Status abort_frame() noexcept;
    Status recreate_swapchain(const FrameWindowState& state) noexcept;
    MeshHandle create_static_mesh(const StaticMeshData& mesh) noexcept;
    bool destroy_mesh(MeshHandle mesh) noexcept;
    bool validate_geometry_slice(MeshHandle mesh, const GeometrySlice& slice) const noexcept;
    WorldPipelineHandle bootstrap_world_pipeline() const noexcept;
    WorldPipelineHandle bootstrap_sampled_opaque_pipeline() const noexcept;
    bool world_pipeline_compatibility(WorldPipelineHandle pipeline,
        WorldPipelineCompatibility& compatibility) const noexcept;
    MainPassCompatibility main_pass_compatibility() const noexcept;
    bool validate_indexed_draw(const IndexedDraw& draw) const noexcept;
    bool publish_gameplay_scene(R5GameplaySceneSnapshot& snapshot,
        const R5GameplayEnvironmentImages& environment) noexcept;
    // Counts the submitted frames whose graph drew a published gameplay scene.
    std::uint64_t gameplay_frames_drawn() const noexcept { return gameplay_frames_drawn_; }
    bool record_indexed_draw(const IndexedDraw& draw) noexcept;
    bool validate_dynamic_indexed_draw(const DynamicIndexedDraw& draw) const noexcept;
    bool record_dynamic_indexed_draw(const DynamicIndexedDraw& draw) noexcept;
    bool record_deferred_static_lmh_draw(const DeferredStaticLmhDraw& draw) noexcept;
    bool record_deferred_dynamic_draw(const DeferredDynamicDraw& draw) noexcept;
    bool record_tree_draw(const TreeDraw& draw) noexcept;
    bool record_lod_draw(const LodDraw& draw) noexcept;
    bool begin_lighting_subpass() noexcept;
    bool render_spot_shadow(const SpotShadowPass& pass) noexcept;
    bool record_point_light(const PointLightDraw& draw) noexcept;
    bool record_spot_light(const SpotLightDraw& draw) noexcept;
    bool record_sun_light(const SunLightDraw& draw) noexcept;
    bool record_emissive(const EmissiveDraw& draw) noexcept;
    bool begin_forward_subpass(const CombineDraw* combine = nullptr) noexcept;
    bool restore_world_depth_range() noexcept;
    TextureHandle create_sampled_image(const TextureImageDescription& image) noexcept;
    TextureHandle reserve_sampled_image(const SampledImageInfo& anticipated) noexcept;
    bool enqueue_sampled_image(TextureHandle texture,
        R5PreparedSampledImage&& image) noexcept;
    bool fail_sampled_image(TextureHandle texture) noexcept;
    bool destroy_sampled_image(TextureHandle texture) noexcept;
    bool sampled_image_info(TextureHandle texture, SampledImageInfo& info) const noexcept;
    // False while the texture still shows its white fallback.
    bool sampled_image_ready(TextureHandle texture) const noexcept;
    SampledOpaqueMaterialHandle create_sampled_opaque_material(
        TextureHandle texture, TextureHandle lightmap = {},
        R4MaterialRecipe recipe = R4MaterialRecipe::Opaque,
        const R4MaterialTextures& surface_textures = {},
        const R4SurfaceLighting& lighting = {}) noexcept;
    bool destroy_sampled_opaque_material(SampledOpaqueMaterialHandle material) noexcept;
    bool retain_sampled_opaque_material(SampledOpaqueMaterialHandle material) noexcept;
    bool release_sampled_opaque_material(SampledOpaqueMaterialHandle material) noexcept;
    bool sampled_opaque_material_texture(SampledOpaqueMaterialHandle material,
        TextureHandle& texture) const noexcept;
    UiPipelineHandle bootstrap_ui_pipeline(UiTopology topology) const noexcept;
    bool record_ui_draw(const UiDraw& draw) noexcept;
    // Moves the UI of this frame so far to the image of the 3D PDA.
    void capture_ui() noexcept;
    // Repeats the last capture if this frame has none: the screen of the PDA
    // fades after its UI has closed.
    void replay_captured_ui() noexcept;
    void set_output_correction(const OutputCorrection& correction) noexcept { output_correction_ = correction; }
    bool request_screenshot() noexcept;
    ScreenshotReadbackResult take_screenshot_result(ScreenshotImage& image) noexcept;

    // The picture of a saved game, see R5SavePicture. Before end_frame():
    void update_save_picture() noexcept { save_picture_update_ = true; }
    void read_save_picture() noexcept { save_picture_read_ = true; }
    bool save_picture_reading() const noexcept { return save_picture_.reading(); }
    void forget_save_picture() noexcept { save_picture_.forget(); }
    // Some frames later, unless it waits for the GPU. An empty picture is an error.
    bool take_save_picture(ScreenshotImage& picture, bool wait = false) noexcept;
    bool stage_render_graph_layout(const R5RenderGraphLayoutPlan& plan,
        std::string& diagnostics) noexcept;
    bool stage_render_graph_layout(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        std::string& diagnostics) noexcept;
    bool stage_render_graph_layout(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        std::string& diagnostics) noexcept;
    bool stage_render_graph_layout(const R5RenderGraphLayoutPlan& layout,
        const R5RenderGraphResourcePlan& resources,
        const R5RenderGraphSynchronizationPlan& synchronization,
        const R5RenderGraphRenderingPlan& rendering,
        std::string& diagnostics) noexcept;
    bool publish_render_graph_layout_at_frame_boundary(
        std::string& diagnostics) noexcept;
    bool stage_render_graph_pipeline_reload(
        const R5RenderGraphRenderingPlan& rendering,
        std::string& diagnostics) noexcept;
    bool publish_render_graph_pipeline_reload_at_frame_boundary(
        std::string& diagnostics) noexcept;
    const R5RenderGraphVulkanLayoutGeneration*
        active_render_graph_layout() const noexcept;
    const R5RenderGraphVulkanLayoutGeneration*
        pending_render_graph_layout() const noexcept;
    void shutdown() noexcept;

    PixelExtent extent() const noexcept;
    bool validation_enabled() const noexcept;
    // What the swapchain was created for.
    bool vsync() const noexcept { return vsync_; }
    // The surface was lost, and begin_frame() tries to make it again.
    bool recovering_surface() const noexcept { return surface_recovery_.has_value(); }
    // The first fatal error. VK_ERROR_DEVICE_LOST cannot be recovered from.
    VkResult failure() const noexcept { return failure_; }
    bool validation_failed() const noexcept;
    bool fatal_failed() const noexcept;
    bool shutdown_failed() const noexcept;
    const FrameStatisticsSnapshot& frame_statistics() const noexcept;
    R5CanonicalGeometryArenaRuntimeStatistics geometry_arena_statistics() const noexcept;

private:
    struct FrameSync { VkSemaphore image_available = VK_NULL_HANDLE; VkFence in_flight = VK_NULL_HANDLE; };
    struct FrameProfileMetric
    {
        double total_ms = 0.0;
        double maximum_ms = 0.0;
        std::uint64_t samples = 0;
    };
    struct FrameProfileNodeSample
    {
        std::string name;
        double cpu_ms = 0.0;
        std::uint32_t query_index = std::numeric_limits<std::uint32_t>::max();
    };
    struct FrameProfileNodeMetric
    {
        std::string name;
        FrameProfileMetric cpu;
        FrameProfileMetric gpu;
    };
    struct FrameProfileSample
    {
        VkQueryPool query_pool = VK_NULL_HANDLE;
        std::array<double, static_cast<std::size_t>(FrameProfileStage::Count)>
            cpu_ms = {};
        std::array<bool, static_cast<std::size_t>(FrameProfileStage::Count)>
            cpu_present = {};
        std::vector<FrameProfileNodeSample> nodes;
        std::uint32_t query_count = 0;
        bool submitted = false;
    };
    struct MeshResource
    {
        VkBuffer vertex_buffer = VK_NULL_HANDLE;
        R5VulkanAllocation vertex_memory = VK_NULL_HANDLE;
        VkBuffer index_buffer = VK_NULL_HANDLE;
        R5VulkanAllocation index_memory = VK_NULL_HANDLE;
        std::array<VertexAttribute, VertexLayout::MaxAttributes> attributes = {};
        std::uint32_t vertex_stride = 0;
        std::uint32_t attribute_count = 0;
        IndexFormat index_format = IndexFormat::Uint32;
        std::uint32_t vertex_count = 0;
        std::uint32_t index_count = 0;
        std::vector<std::byte> index_bytes;
        R5CanonicalGeometryArenaAddresses canonical_addresses;
        std::uint32_t generation = 1;
        bool occupied = false;
    };
    struct WorldPipelineResource
    {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkRenderPass render_pass = VK_NULL_HANDLE;
        std::array<VertexAttribute, VertexLayout::MaxAttributes> attributes = {};
        std::uint32_t vertex_stride = 0;
        std::uint32_t attribute_count = 0;
        MainPassCompatibility main_pass;
        WorldDrawKind draw_kind = WorldDrawKind::PositionColor;
        WorldTopology topology = WorldTopology::TriangleList;
        std::uint32_t generation = 1;
        bool occupied = false;
    };
    struct SampledOpaqueMaterialResource
    {
        TextureHandle texture;
        TextureHandle lightmap;
        R4MaterialTextures surface_textures;
        R4MaterialRecipe recipe = R4MaterialRecipe::Opaque;
        R4SurfaceLighting lighting;
        VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
        VkDescriptorSet deferred_descriptor_set = VK_NULL_HANDLE;
        std::uint32_t retain_count = 0;
        std::uint32_t generation = 1;
        bool occupied = false;
    };
    struct UiPipelineResource
    {
        VkPipeline pipeline = VK_NULL_HANDLE;
        detail::UiTopologyClass topology_class =
            detail::UiTopologyClass::Triangle;
        std::uint32_t generation = 1;
        bool occupied = false;
    };
    struct TextureResource
    {
        VkImage image = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
        VkDescriptorSet ui_descriptor_set = VK_NULL_HANDLE;
        SampledImageInfo info;
        std::uint64_t gameplay_descriptor_generation = 0;
        std::uint32_t gameplay_descriptor_binding = 0;
        std::uint32_t gameplay_descriptor_index =
            std::numeric_limits<std::uint32_t>::max();
        std::uint32_t material_ref_count = 0;
        std::uint32_t generation = 1;
        R5SampledImageResidency residency = R5SampledImageResidency::Failed;
        bool owns_image = false;
        bool occupied = false;
    };
    struct PendingTextureUpload
    {
        R5SampledImageTicket ticket;
        R5PreparedSampledImage image;
    };
    struct SampledImageStagingChunk
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkMemoryPropertyFlags properties = 0;
    };
    struct SubmittedTextureUpload
    {
        R5SampledImageTicket ticket;
        VkImage image = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    struct SampledImageUploadBatch
    {
        VkCommandBuffer command = VK_NULL_HANDLE;
        std::uint64_t timeline_value = 0;
        std::vector<SubmittedTextureUpload> uploads;
    };
    struct RetiredTextureResource
    {
        TextureResource resource;
        std::uint64_t timeline_value = 0;
    };
    struct RetiredDescriptorSets
    {
        std::vector<VkDescriptorSet> sets;
        std::uint64_t timeline_value = 0;
    };
    struct DynamicUploadChunk
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkDeviceSize capacity = 0;
        VkDeviceSize used = 0;
        VkMemoryPropertyFlags properties = 0;
    };
    struct DynamicUploadFrame { std::vector<DynamicUploadChunk> chunks; };
    struct GameplayUploadFrame
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
        VkDeviceSize capacity = 0;
        std::uint64_t static_revision = 0;
        std::vector<R5RenderGraphExternalBuffer> resources;
    };
    struct GameplayStaticCache
    {
        std::vector<std::uint32_t> geometry_generations;
        std::vector<std::uint32_t> material_generations;
        std::vector<R5GpuGeometryRecord> geometries;
        std::vector<R5GpuMaterialRecord> materials;
        std::uint64_t descriptor_generation = 0;
        std::uint64_t revision = 0;
        bool valid = false;
    };
    struct UiDrawPacket
    {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
        VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize vertex_offset = 0;
        VkDeviceSize index_offset = 0;
        VkRect2D scissor = {};
        UiTopology topology = UiTopology::TriangleList;
        std::uint32_t index_count = 0;
        bool push_bootstrap_transform = false;
    };
    struct UiDrawCopies
    {
        // Their pointers are stale; the vertices and indices follow each other.
        std::vector<UiDraw> draws;
        std::vector<VertexTL> vertices;
        std::vector<std::uint32_t> indices;
    };
    struct SpotShadowPageResource
    {
        VkImage image = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkQueryPool query_pool = VK_NULL_HANDLE;
        bool initialized = false;
    };

    static VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) noexcept;
    void emit(DiagnosticSeverity severity, const char* operation, VkResult result, const char* format, ...) const noexcept;
    // Render thread only: both write frame state that other threads must not touch.
    Status fail(const char* operation, VkResult result, const char* message) noexcept;
    bool check(VkResult result, const char* operation) noexcept;
    // For the texture upload path on any thread. Reports the failure, and leaves
    // a lost device for the render thread to turn into a fatal state.
    bool check_upload(VkResult result, const char* operation) noexcept;
    VkResult wait_device_idle() noexcept;
    bool create_shader_module(std::string_view shader_name, R5ShaderStage stage,
        const std::uint32_t* embedded_spirv, std::size_t embedded_size,
        const char* operation, VkShaderModule& shader_module,
        std::string_view recipe_identity = {}) noexcept;
    bool create_instance();
    bool select_physical_device();
    bool create_device();
    bool create_descriptor_resources();
    bool create_material_lut();
    bool create_neutral_light_texture();
    bool create_neutral_environment_texture();
    bool create_luminance_resources();
    bool record_luminance_passes(VkCommandBuffer command);
    bool record_post_combine_pass(VkCommandBuffer command);
    bool record_render_graph(VkCommandBuffer command);
    bool record_aborted_frame(VkCommandBuffer command);
    void omit_unusable_gameplay_resources();
    bool upload_empty_gameplay_scene();
    bool upload_gameplay_scene(std::string& diagnostics);
    bool ensure_gameplay_upload_capacity(
        GameplayUploadFrame& upload, VkDeviceSize capacity,
        std::string& diagnostics);
    bool queue_ui_draw(const UiDraw& draw, std::vector<UiDrawPacket>& packets) noexcept;
    bool record_ui_packets(
        VkCommandBuffer command, const std::vector<UiDrawPacket>& packets);
    void destroy_luminance_resources() noexcept;
    bool create_spot_shadow_resources();
    bool ensure_spot_shadow_pages(std::uint32_t page_count);
    bool allocate_spot_shadow_page_descriptors(
        VkImageView page_view,
        std::vector<VkDescriptorSet>& descriptor_sets);
    bool create_pipeline_layout();
    bool create_sync_objects();
    void collect_frame_profile(std::uint32_t frame_index) noexcept;
    void report_frame_profile() noexcept;
    void set_frame_profile_cpu(FrameProfileStage stage, double milliseconds) noexcept;
    void create_pipeline_cache();
    void save_pipeline_cache() noexcept;
    // Saves on another thread, so that the frame does not wait for the driver or the disk.
    void start_pipeline_cache_save() noexcept;
    Status create_swapchain(const FrameWindowState& state, bool recreation);
    Status begin_frame_impl(const FrameWindowState& state);
    Status end_frame_impl();
    Status recreate_swapchain_impl(const FrameWindowState& state, bool surface_lost = false);
    // Tries again in later frames, and gives up after some seconds.
    Status recover_surface(const FrameWindowState& state);
    bool render_graph_matches_swapchain() const noexcept;
    VkResult wait_pending_present_fences(const std::vector<VkFence>& fences,
        std::vector<bool>& pending) noexcept;
    bool create_uploaded_buffer(const void* data, VkDeviceSize size, VkBufferUsageFlags usage,
        const char* label, VkBuffer& buffer, R5VulkanAllocation& memory) noexcept;
    bool immediate_submit(VkCommandBuffer command) noexcept;
    // Lowers the resolution of an image that would exceed the memory budget.
    void fit_texture_budget(R5PreparedSampledImage& image);
    bool create_sampled_image_descriptors(TextureResource& texture,
        VkImageView view) noexcept;
    bool create_sampled_image_streaming_resources() noexcept;
    bool process_sampled_image_streaming() noexcept;
    void sampled_image_upload_worker() noexcept;
    void stop_sampled_image_upload_worker() noexcept;
    void submit_sampled_image_uploads(std::uint64_t completed_value) noexcept;
    bool publish_completed_sampled_image_uploads(
        std::uint64_t completed_value) noexcept;
    void collect_retired_sampled_images(std::uint64_t completed_value) noexcept;
    void destroy_sampled_image_streaming_resources() noexcept;
    bool allocate_dynamic_upload(VkDeviceSize vertex_size, VkDeviceSize index_size,
        DynamicUploadChunk*& chunk, VkDeviceSize& vertex_offset, VkDeviceSize& index_offset) noexcept;
    bool flush_dynamic_upload(const DynamicUploadChunk& chunk, VkDeviceSize offset, VkDeviceSize size) noexcept;
    bool set_render_domain(RenderDomain domain) noexcept;
    void reset_dynamic_upload(std::uint32_t frame) noexcept;
    void destroy_dynamic_upload() noexcept;
    void destroy_mesh_resource(MeshResource& mesh) noexcept;
    void destroy_texture_resource(TextureResource& texture) noexcept;
    void invalidate_world_pipelines() noexcept;
    void destroy_ui_pipelines() noexcept;
    void destroy_swapchain() noexcept;
    void fail_screenshot(const char* reason, VkResult result = VK_SUCCESS) noexcept;

    VulkanSurfaceProvider& surface_provider_;
    R5ShaderProgramProvider* shader_program_provider_ = nullptr;
    R5ShaderCacheStorage* pipeline_cache_storage_ = nullptr;
    DiagnosticCallback diagnostic_callback_ = nullptr;
    void* diagnostic_user_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    R5VulkanMemoryAllocator memory_allocator_;
    VkQueue graphics_queue_ = VK_NULL_HANDLE;
    VkQueue present_queue_ = VK_NULL_HANDLE;
    std::unique_ptr<R5RenderGraphVulkanLayoutOwner>
        render_graph_layouts_;
    std::uint32_t graphics_family_ = 0;
    std::uint32_t present_family_ = 0;
    detail::SwapchainMaintenance1Flavor swapchain_maintenance1_flavor_ = detail::SwapchainMaintenance1Flavor::None;
    bool khr_surface_maintenance1_enabled_ = false;
    bool ext_surface_maintenance1_enabled_ = false;
    bool memory_budget_enabled_ = false;
    VkCommandPool command_pool_ = VK_NULL_HANDLE;
    VkCommandPool sampled_image_command_pool_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout sampled_image_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout ui_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout deferred_static_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout surface_copy_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout luminance_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout post_combine_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout point_light_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout spot_light_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout shadowed_spot_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout sun_mask_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout sun_light_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout emissive_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkSampler clamp_sampler_ = VK_NULL_HANDLE;
    VkSampler point_clamp_sampler_ = VK_NULL_HANDLE;
    VkSampler shadow_compare_sampler_ = VK_NULL_HANDLE;
    VkSampler wrap_sampler_ = VK_NULL_HANDLE;
    bool base_sampler_anisotropy_enabled_ = false;
    float base_sampler_anisotropy_ = 1.0f;
    VkBuffer deferred_transform_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation deferred_transform_memory_ = VK_NULL_HANDLE;
    void* deferred_transform_mapped_ = nullptr;
    VkDeviceSize deferred_transform_stride_ = 0;
    VkMemoryPropertyFlags deferred_transform_memory_properties_ = 0;
    std::array<std::uint32_t, FramesInFlight> deferred_transform_counts_ = {};
    VkBuffer tree_static_globals_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation tree_static_globals_memory_ = VK_NULL_HANDLE;
    void* tree_static_globals_mapped_ = nullptr;
    VkDeviceSize tree_static_globals_stride_ = 0;
    VkMemoryPropertyFlags tree_static_globals_memory_properties_ = 0;
    VkBuffer tree_constants_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation tree_constants_memory_ = VK_NULL_HANDLE;
    void* tree_constants_mapped_ = nullptr;
    VkDeviceSize tree_constants_stride_ = 0;
    VkMemoryPropertyFlags tree_constants_memory_properties_ = 0;
    std::array<std::uint32_t, FramesInFlight> tree_constant_counts_ = {};
    VkBuffer dynamic_light_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation dynamic_light_memory_ = VK_NULL_HANDLE;
    void* dynamic_light_mapped_ = nullptr;
    VkDeviceSize dynamic_light_stride_ = 0;
    VkMemoryPropertyFlags dynamic_light_memory_properties_ = 0;
    std::array<std::uint32_t, FramesInFlight> light_constant_counts_ = {};
    VkBuffer ui_constants_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation ui_constants_memory_ = VK_NULL_HANDLE;
    void* ui_constants_mapped_ = nullptr;
    VkMemoryPropertyFlags ui_constants_memory_properties_ = 0;
    VkBuffer combine_globals_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation combine_globals_memory_ = VK_NULL_HANDLE;
    void* combine_globals_mapped_ = nullptr;
    VkDeviceSize combine_globals_stride_ = 0;
    VkMemoryPropertyFlags combine_globals_memory_properties_ = 0;
    VkBuffer post_combine_globals_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation post_combine_globals_memory_ = VK_NULL_HANDLE;
    void* post_combine_globals_mapped_ = nullptr;
    VkDeviceSize post_combine_globals_stride_ = 0;
    VkMemoryPropertyFlags post_combine_globals_memory_properties_ = 0;
    VkBuffer luminance_vertex_globals_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation luminance_vertex_globals_memory_ = VK_NULL_HANDLE;
    void* luminance_vertex_globals_mapped_ = nullptr;
    VkDeviceSize luminance_vertex_globals_stride_ = 0;
    VkMemoryPropertyFlags luminance_vertex_globals_memory_properties_ = 0;
    VkBuffer luminance_globals_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation luminance_globals_memory_ = VK_NULL_HANDLE;
    void* luminance_globals_mapped_ = nullptr;
    VkDeviceSize luminance_globals_stride_ = 0;
    VkMemoryPropertyFlags luminance_globals_memory_properties_ = 0;
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout ui_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout deferred_static_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout surface_copy_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout luminance_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout post_combine_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout point_light_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout spot_light_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout shadowed_spot_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout sun_mask_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout sun_light_pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout emissive_pipeline_layout_ = VK_NULL_HANDLE;
    VkImage material_lut_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation material_lut_memory_ = VK_NULL_HANDLE;
    VkImageView material_lut_view_ = VK_NULL_HANDLE;
    VkImage neutral_light_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation neutral_light_memory_ = VK_NULL_HANDLE;
    VkImageView neutral_light_view_ = VK_NULL_HANDLE;
    VkImageView neutral_black_view_ = VK_NULL_HANDLE;
    VkImageView neutral_black_array_view_ = VK_NULL_HANDLE;
    VkImage neutral_environment_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation neutral_environment_memory_ = VK_NULL_HANDLE;
    VkImageView neutral_environment_view_ = VK_NULL_HANDLE;
    VkImage neutral_shadow_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation neutral_shadow_memory_ = VK_NULL_HANDLE;
    VkImageView neutral_shadow_view_ = VK_NULL_HANDLE;
    std::vector<SpotShadowPageResource> spot_shadow_pages_;
    VkPipeline spot_shadow_pipeline_ = VK_NULL_HANDLE;
    VkPipeline spot_shadow_model_aref_pipeline_ = VK_NULL_HANDLE;
    VkPipeline spot_shadow_static_pipeline_ = VK_NULL_HANDLE;
    VkPipeline spot_shadow_static_aref_pipeline_ = VK_NULL_HANDLE;
    std::array<VkPipeline, 4> spot_shadow_tree_pipelines_ = {};
    std::array<VkCommandBuffer, FramesInFlight>
        spot_shadow_command_buffers_ = {};
    std::array<VkFence, FramesInFlight> spot_shadow_fences_ = {};
    std::array<bool, FramesInFlight>
        spot_shadow_submission_pending_ = {};
    std::array<std::vector<std::size_t>, FramesInFlight>
        spot_shadow_query_casters_;
    bool spot_shadow_query_reported_ = false;
    VkPhysicalDeviceProperties physical_device_properties_ = {};
    std::vector<MeshResource> meshes_;
    std::vector<std::uint32_t> retired_mesh_generations_;
    std::vector<TextureResource> textures_;
    R5SampledImageStreamingLedger sampled_image_ledger_;
    R5SampledImageStagingLayout sampled_image_staging_layout_;
    std::vector<SampledImageStagingChunk> sampled_image_staging_chunks_;
    std::vector<PendingTextureUpload> pending_texture_uploads_;
    std::vector<SampledImageUploadBatch> submitted_texture_uploads_;
    std::vector<RetiredTextureResource> retired_textures_;
    std::vector<RetiredDescriptorSets> retired_texture_descriptor_sets_;
    VkSemaphore graphics_timeline_ = VK_NULL_HANDLE;
    std::uint64_t next_graphics_timeline_value_ = 1;
    std::uint64_t last_graphics_timeline_value_ = 0;
    std::mutex sampled_image_streaming_mutex_;
    std::condition_variable sampled_image_streaming_wake_;
    std::thread sampled_image_upload_thread_;
    bool sampled_image_upload_stop_ = false;
    std::atomic<bool> upload_device_lost_ = false;
    std::mutex graphics_queue_mutex_;
    std::vector<SampledOpaqueMaterialResource> sampled_opaque_materials_;
    std::array<DynamicUploadFrame, FramesInFlight> dynamic_uploads_ = {};
    R5CanonicalGeometryArena canonical_geometry_arena_;
    std::array<GameplayUploadFrame, FramesInFlight> gameplay_uploads_ = {};
    GameplayStaticCache gameplay_static_cache_;
    std::array<std::vector<UiDrawPacket>, FramesInFlight> ui_draw_packets_ = {};
    std::array<std::vector<UiDrawPacket>, FramesInFlight> captured_ui_packets_ = {};
    // The game says only after the draws that they belong to the PDA. So R5
    // copies the UI of a frame if the frame before had a capture.
    UiDrawCopies ui_copies_;
    UiDrawCopies captured_ui_;
    bool copies_ui_ = false;
    bool ui_captured_ = false;
    std::uint64_t dynamic_upload_reset_count_ = 0;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchain_format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent_ = {};
    bool swapchain_transfer_source_ = false;
    PixelExtent observed_extent_ = {};
    std::vector<VkImage> images_;
    R5FrameResources frame_resources_;
    R5CompiledFrameRecipe frame_recipe_;
    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    VkPipeline surface_copy_pipeline_ = VK_NULL_HANDLE;
    VkPipeline post_combine_pipeline_ = VK_NULL_HANDLE;
    struct LuminanceImage
    {
        VkImage image = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    };
    std::array<LuminanceImage, FramesInFlight> luminance_64_;
    std::array<LuminanceImage, FramesInFlight> luminance_8_;
    std::array<std::array<LuminanceImage, 2>, FramesInFlight>
        luminance_history_;
    VkPipeline luminance_64_pipeline_ = VK_NULL_HANDLE;
    VkPipeline luminance_8_pipeline_ = VK_NULL_HANDLE;
    VkPipeline luminance_adapt_pipeline_ = VK_NULL_HANDLE;
    VkBuffer luminance_build_vertex_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation luminance_build_vertex_memory_ = VK_NULL_HANDLE;
    VkBuffer luminance_filter_vertex_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation luminance_filter_vertex_memory_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> luminance_64_descriptor_sets_;
    std::array<VkDescriptorSet, FramesInFlight>
        luminance_8_descriptor_sets_ = {};
    std::array<VkDescriptorSet, FramesInFlight>
        luminance_adapt_descriptor_sets_ = {};
    std::array<std::uint32_t, FramesInFlight>
        luminance_history_source_ = {};
    CombineDraw luminance_parameters_ = {};
    float luminance_adapt_factor_ = 0.5f;
    bool luminance_supported_ = false;
    VkPipeline point_light_pipeline_ = VK_NULL_HANDLE;
    VkPipeline reflected_light_pipeline_ = VK_NULL_HANDLE;
    VkPipeline spot_light_pipeline_ = VK_NULL_HANDLE;
    VkPipeline shadowed_spot_light_pipeline_ = VK_NULL_HANDLE;
    VkPipeline light_mask_back_pipeline_ = VK_NULL_HANDLE;
    VkPipeline light_mask_front_pipeline_ = VK_NULL_HANDLE;
    VkPipeline sun_mask_pipeline_ = VK_NULL_HANDLE;
    VkPipeline sun_light_pipeline_ = VK_NULL_HANDLE;
    std::array<VkPipeline, 3> emissive_pipelines_ = {};
    VkBuffer surface_copy_vertex_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation surface_copy_vertex_memory_ = VK_NULL_HANDLE;
    VkBuffer post_combine_vertex_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation post_combine_vertex_memory_ = VK_NULL_HANDLE;
    VkBuffer sun_volume_vertex_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation sun_volume_vertex_memory_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> surface_copy_descriptor_sets_;
    std::vector<VkDescriptorSet> post_combine_descriptor_sets_;
    std::vector<VkDescriptorSet> point_light_descriptor_sets_;
    std::vector<VkDescriptorSet> spot_light_descriptor_sets_;
    std::vector<VkDescriptorSet> shadowed_spot_descriptor_sets_;
    std::vector<VkDescriptorSet> sun_mask_descriptor_sets_;
    std::vector<VkDescriptorSet> sun_light_descriptor_sets_;
    std::vector<VkDescriptorSet> emissive_descriptor_sets_;
    WorldPipelineResource bootstrap_world_pipeline_;
    WorldPipelineResource bootstrap_sampled_opaque_pipeline_;
    WorldPipelineResource deferred_static_lmh_flat_pipeline_;
    WorldPipelineResource deferred_static_flat_pipeline_;
    WorldPipelineResource deferred_static_lmh_aref_flat_pipeline_;
    WorldPipelineResource deferred_static_aref_flat_pipeline_;
    WorldPipelineResource deferred_static_terrain_flat_pipeline_;
    WorldPipelineResource deferred_model_flat_pipeline_;
    WorldPipelineResource deferred_model_aref_flat_pipeline_;
    WorldPipelineResource deferred_tree_wind_flat_pipeline_;
    WorldPipelineResource deferred_tree_static_flat_pipeline_;
    WorldPipelineResource deferred_tree_wind_blend_flat_pipeline_;
    WorldPipelineResource deferred_tree_static_blend_flat_pipeline_;
    WorldPipelineResource deferred_lod_pipeline_;
    std::array<UiPipelineResource, 2> ui_pipelines_ = {};
    std::vector<VkFramebuffer> framebuffers_;
    std::vector<VkCommandBuffer> command_buffers_;
    std::vector<VkFence> image_in_flight_;
    std::vector<VkSemaphore> render_finished_;
    std::vector<VkFence> present_fences_;
    std::vector<bool> present_fence_pending_;

    std::array<FrameSync, FramesInFlight> frames_ = {};
    std::array<FrameProfileSample, FramesInFlight> frame_profiles_ = {};
    std::array<FrameProfileMetric,
        static_cast<std::size_t>(FrameProfileStage::Count)>
        frame_profile_cpu_ = {};
    std::vector<FrameProfileNodeMetric> frame_profile_nodes_;
    std::uint64_t frame_profile_samples_ = 0;
    FrameStatisticsSnapshot frame_statistics_;
    bool frame_profile_gpu_enabled_ = false;
    std::uint32_t frame_index_ = 0;
    std::uint32_t image_index_ = 0;
    FrameWindowState frame_window_state_ = {};
    bool frame_acquired_ = false;
    bool frame_aborted_ = false;
    bool gameplay_published_ = false;
    std::uint64_t gameplay_frames_drawn_ = 0;
    bool lighting_subpass_active_ = false;
    bool forward_subpass_active_ = false;
    bool recreate_after_present_ = false;
    VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
    std::size_t saved_pipeline_cache_size_ = 0;
    std::future<void> pipeline_cache_save_;
    bool vsync_ = true;
    VkResult failure_ = VK_SUCCESS;
    struct SurfaceRecovery
    {
        std::chrono::steady_clock::time_point deadline;
        std::chrono::steady_clock::time_point next_attempt;
    };
    std::optional<SurfaceRecovery> surface_recovery_;
    bool validation_requested_ = false;
    bool validation_enabled_ = false;
    std::atomic<bool> validation_failed_ = false;
    std::uint64_t resource_owner_ = 0;
    bool initialized_ = false;
    bool fatal_ = false;
    bool sampled_image_allocation_exhausted_ = false;
    bool texture_budget_reported_ = false;
    bool shutdown_failed_ = false;
    bool screenshot_requested_ = false;
    bool render_graph_execution_reported_ = false;
    bool graph_only_execution_reported_ = false;
    R5GameplaySceneSnapshot gameplay_scene_;
    R5GameplayEnvironmentImages gameplay_environment_images_;
    bool gameplay_scene_reported_ = false;
    bool gameplay_static_cache_reported_ = false;
    bool gameplay_omission_reported_ = false;
    ScreenshotReadbackResult screenshot_result_ = ScreenshotReadbackResult::None;
    ScreenshotImage screenshot_image_;
    OutputCorrection output_correction_;
    // Of the kept picture and of the one that is read.
    OutputCorrection save_picture_correction_;
    OutputCorrection read_picture_correction_;
    R5SavePicture save_picture_;
    bool save_picture_update_ = false;
    bool save_picture_read_ = false;
};
} // namespace xray::render::r5
