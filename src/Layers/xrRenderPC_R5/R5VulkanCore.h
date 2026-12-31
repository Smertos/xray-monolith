#pragma once

#include "R5CanonicalGeometryArena.h"
#include "R5CaptureReadback.h"
#include "R5DrawPacket.h"
#include "R5FrameResources.h"
#include "R5GameplayScene.h"
#include "R5InputPacer.h"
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
#include <span>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace xray::profiler
{
class GpuClockFiles;
class GpuClockSampler;
}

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
    // From the begin of the first node to the end of the last one.
    FrameStatisticsMetric gpu;
    std::uint64_t completed_frames = 0;
};

const char* frame_profile_stage_name(FrameProfileStage stage) noexcept;

namespace detail
{
// A device writes only the lower bits of its clock, so it starts again at zero.
// An Intel GPU does that about every hour.
std::uint64_t elapsed_timestamp(std::uint64_t begin, std::uint64_t end, std::uint32_t valid_bits) noexcept;
// A pass begins when the GPU reads its commands, often while the passes before it
// still work. Its own time starts when the last of them has ended.
std::uint64_t own_timestamp(std::uint64_t begin, std::uint64_t end, std::uint64_t previous_end,
    std::uint32_t valid_bits) noexcept;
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
    // Call it right before the game reads the input of the next frame, always. If "wait"
    // is set, it returns as late as possible without making the GPU idle.
    void wait_before_input(bool wait) noexcept;
    // The times of the passes on the CPU and the GPU, or only those of the whole frame.
    void measure_passes(bool enabled) noexcept { measure_passes_ = enabled; }
    // Drops the frame's recorded content. end_frame() then presents a cleared
    // image, so a rejected frame does not cost the device. Returns Fatal only if
    // the core already failed.
    Status abort_frame() noexcept;
    Status recreate_swapchain(const FrameWindowState& state) noexcept;
    MeshHandle create_static_mesh(const StaticMeshData& mesh) noexcept;
    // For draws with a skin_palette_offset. Also possible while a frame is recorded,
    // because most models are first seen then.
    MeshHandle create_skinned_mesh(std::span<const R5GpuSkinnedVertex> vertices,
        std::span<const std::uint32_t> indices) noexcept;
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
    // Whether a pixel of the last finished frame could be in the sun. Also true if that is
    // not known.
    bool sun_wanted() const noexcept { return sun_wanted_; }
    bool record_indexed_draw(const IndexedDraw& draw) noexcept;
    TextureHandle create_sampled_image(const TextureImageDescription& image) noexcept;
    TextureHandle reserve_sampled_image(const SampledImageInfo& anticipated) noexcept;
    bool enqueue_sampled_image(TextureHandle texture,
        R5PreparedSampledImage&& image) noexcept;
    bool fail_sampled_image(TextureHandle texture) noexcept;
    // Whether so many more bytes would make textures shrink. The caller can then
    // release textures that nothing uses.
    bool texture_memory_short(std::uint64_t bytes) const;
    // GPU memory of all sampled images, with the ones that the frames in flight
    // still hold.
    std::uint64_t texture_bytes() const;
    // Textures that lost mips and fit at full size now. The caller must prepare
    // each again and pass it to enqueue_sampled_image or fail_sampled_image. The
    // smaller version stays in use until then.
    std::vector<TextureHandle> reload_reduced_textures();
    void set_system_memory_probe(std::uint64_t (*probe)() noexcept) noexcept;
    bool destroy_sampled_image(TextureHandle texture) noexcept;
    bool sampled_image_info(TextureHandle texture, SampledImageInfo& info) const noexcept;
    // False while the texture still shows its white fallback.
    bool sampled_image_ready(TextureHandle texture) const noexcept;
    // Until the texture arrives, or fails for good. A draw shows a dark grey
    // placeholder until then, and after a failure.
    bool sampled_image_loading(TextureHandle texture) const noexcept;
    bool sampled_images_loading() const noexcept;
    // r__tf_aniso and r__tf_mipbias. Returns whether something changed; the render
    // graph must then be staged again, between two frames.
    // "scale_bias" is the part of the bias that makes up for a smaller scene.
    bool set_texture_filter(float anisotropy, float mip_bias, float scale_bias = 0.f,
        const R5MapFilters& maps = {}) noexcept;
    // Sizes of the sun shadow maps, in the same way. The graph file has the sizes for
    // the default quality.
    bool set_sun_shadow_sizes(const std::array<std::uint32_t, 3>& sizes) noexcept;
    // Width and height of the scene in percent of the screen, in the same way.
    bool set_render_scale(std::uint32_t percent) noexcept;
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
    const OutputCorrection& output_correction() const noexcept { return output_correction_; }
    bool request_screenshot() noexcept;
    ScreenshotReadbackResult take_screenshot_result(ScreenshotImage& image) noexcept;
    // The next frame copies its images, waits for the GPU and offers the result.
    void request_capture() noexcept { capture_requested_ = true; }
    bool take_capture(std::vector<CapturedImage>& images) noexcept;
    const VkPhysicalDeviceProperties& device_properties() const noexcept { return physical_device_properties_; }
    std::string driver_description() const;
    // Null if the driver does not tell the clock of the GPU.
    const profiler::GpuClockFiles* gpu_clock_files() const noexcept;
    // What this process uses, and what the driver allows it.
    R5VulkanHeapBudget video_memory() const noexcept;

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
        std::string& diagnostics, bool keep_active = false) noexcept;
    // Brings back the graph that a publication with keep_active replaced. False if
    // there is none for the present swapchain; then it must be staged again.
    bool switch_to_kept_render_graph() noexcept;
    void forget_kept_render_graph() noexcept;
    // Empties what the graph keeps between frames: the exposure, the rain, and the maps of
    // lamps and rain. The renderer must also draw these maps again. Waits for the GPU.
    void clear_persistent_resources() noexcept;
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
    // The size in which the active graph draws the scene. The UI has that of extent().
    PixelExtent scene_extent() const noexcept;
    bool validation_enabled() const noexcept;
    // The shaders can calculate with 16-bit floats.
    bool shader_float16() const noexcept { return shader_float16_; }
    bool vertex_waves() const noexcept { return vertex_waves_; }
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
        std::uint32_t history_number = 0;
        std::uint32_t query_count = 0;
        std::optional<R5InputPacer::Clock::time_point> input_time;
        bool submitted = false;
    };
    struct MeshResource
    {
        std::array<VertexAttribute, VertexLayout::MaxAttributes> attributes = {};
        std::uint32_t vertex_stride = 0;
        std::uint32_t attribute_count = 0;
        IndexFormat index_format = IndexFormat::Uint32;
        std::uint32_t vertex_count = 0;
        std::uint32_t index_count = 0;
        // Shared by meshes with the same indices.
        std::shared_ptr<const std::vector<std::byte>> index_storage;
        std::span<const std::byte> index_bytes;
        R5CanonicalGeometryArenaAddresses canonical_addresses;
        std::uint32_t generation = 1;
        // Bones that a skinned mesh needs, and 0 for all others.
        std::uint32_t bone_count = 0;
        bool occupied = false;
    };
    struct RetiredGeometry
    {
        R5CanonicalGeometryArenaAddresses addresses;
        std::uint64_t timeline_value = 0;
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
        // Mips that it lost for lack of memory.
        std::uint32_t reduced_mips = 0;
        // Only for the main thread. The ledger knows more, behind its lock.
        bool resident = false;
        bool loading = false;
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
        VkDeviceAddress address = 0;
        // Of the indices that the frame brings.
        VkDeviceSize indices_offset = 0;
        std::uint64_t static_revision = 0;
        std::vector<R5RenderGraphExternalBuffer> resources;
    };
    // The vertices of animated models after skinning.
    struct SkinnedVertexBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        R5VulkanAllocation memory = VK_NULL_HANDLE;
        VkDeviceAddress address = 0;
        VkDeviceSize capacity = 0;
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

    static VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
        VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) noexcept;
    [[gnu::format(printf, 5, 6)]] void emit(DiagnosticSeverity severity, const char* operation, VkResult result, const char* format, ...) const noexcept;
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
    void sample_gpu_clock() noexcept;
    bool create_descriptor_resources();
    bool create_material_lut();
    bool create_neutral_light_texture();
    bool create_neutral_environment_texture();
    bool record_render_graph(VkCommandBuffer command);
    bool record_aborted_frame(VkCommandBuffer command);
    void omit_unusable_gameplay_resources();
    bool upload_empty_gameplay_scene();
    bool upload_gameplay_scene(std::string& diagnostics);
    bool ensure_gameplay_upload_capacity(
        GameplayUploadFrame& upload, VkDeviceSize capacity,
        std::string& diagnostics);
    void destroy_skinned_vertices(SkinnedVertexBuffer& target) noexcept;
    bool ensure_skinned_vertex_capacity(
        SkinnedVertexBuffer& target, VkDeviceSize capacity, std::string& diagnostics);
    bool place_draw_indices(std::string& diagnostics);
    bool place_skinned_draws(std::string& diagnostics);
    MeshHandle publish_mesh(MeshResource&& resource, const char* operation);
    bool queue_ui_draw(const UiDraw& draw, std::vector<UiDrawPacket>& packets) noexcept;
    bool record_ui_packets(
        VkCommandBuffer command, const std::vector<UiDrawPacket>& packets);
    bool create_pipeline_layout();
    bool create_sync_objects();
    void collect_frame_profile(std::uint32_t frame_index) noexcept;
    void report_frame_profile() noexcept;
    // The time of the GPU now, and the same moment on the clock of the processor.
    bool read_gpu_time(std::uint64_t& gpu, R5InputPacer::Clock::time_point& cpu) noexcept;
    bool synchronize_profiler_clock() noexcept;
    void plot_memory() noexcept;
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
    // These need the lock of the streaming state.
    R5TextureMemory texture_memory() const;
    // Returns the number of mips that the image lost.
    std::uint32_t fit_texture_memory(R5PreparedSampledImage& image);
    bool create_sampled_image_descriptors(TextureResource& texture,
        VkImageView view) noexcept;
    bool create_sampled_image_streaming_resources() noexcept;
    bool process_sampled_image_streaming() noexcept;
    void sampled_image_upload_worker() noexcept;
    void stop_sampled_image_upload_worker() noexcept;
    void submit_sampled_image_uploads(std::uint64_t completed_value,
        std::unique_lock<std::mutex>& streaming_lock) noexcept;
    bool publish_completed_sampled_image_uploads(
        std::uint64_t completed_value) noexcept;
    void collect_retired_sampled_images(std::uint64_t completed_value) noexcept;
    void destroy_sampled_image_staging() noexcept;
    void destroy_sampled_image_streaming_resources() noexcept;
    bool allocate_dynamic_upload(VkDeviceSize vertex_size, VkDeviceSize index_size,
        DynamicUploadChunk*& chunk, VkDeviceSize& vertex_offset, VkDeviceSize& index_offset) noexcept;
    bool flush_dynamic_upload(const DynamicUploadChunk& chunk, VkDeviceSize offset, VkDeviceSize size) noexcept;
    void reset_dynamic_upload(std::uint32_t frame) noexcept;
    void destroy_dynamic_upload() noexcept;
    bool collect_retired_geometry() noexcept;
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
    bool shader_float16_ = false;
    bool vertex_waves_ = false;
    bool calibrated_timestamps_enabled_ = false;
    R5InputPacer input_pacer_;
    // When the game read the input of the next frame.
    std::optional<R5InputPacer::Clock::time_point> input_time_;
    std::unique_ptr<profiler::GpuClockSampler> gpu_clock_sampler_;
    VkCommandPool command_pool_ = VK_NULL_HANDLE;
    VkCommandPool sampled_image_command_pool_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout sampled_image_layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout ui_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkSampler clamp_sampler_ = VK_NULL_HANDLE;
    VkSampler point_clamp_sampler_ = VK_NULL_HANDLE;
    VkSampler shadow_sampler_ = VK_NULL_HANDLE;
    std::array<std::uint32_t, 3> sun_shadow_sizes_ = {};
    std::uint32_t render_scale_ = 100;
    // The current ones of texture_samplers_, with and without anisotropy.
    VkSampler wrap_sampler_ = VK_NULL_HANDLE;
    VkSampler linear_sampler_ = VK_NULL_HANDLE;
    std::array<VkSampler, R5GameplayMapKinds> map_samplers_ = {};
    struct TextureSampler
    {
        float anisotropy = 1.f;
        float mip_bias = 0.f;
        VkSamplerMipmapMode mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        VkSampler sampler = VK_NULL_HANDLE;
    };
    // Frames in flight and descriptors may still use an old one, and there are few
    // settings, so all of them stay until the device shuts down.
    std::vector<TextureSampler> texture_samplers_;
    bool base_sampler_anisotropy_enabled_ = false;
    float base_sampler_anisotropy_ = 1.0f;
    VkBuffer ui_constants_buffer_ = VK_NULL_HANDLE;
    R5VulkanAllocation ui_constants_memory_ = VK_NULL_HANDLE;
    void* ui_constants_mapped_ = nullptr;
    VkMemoryPropertyFlags ui_constants_memory_properties_ = 0;
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout ui_pipeline_layout_ = VK_NULL_HANDLE;
    VkImage material_lut_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation material_lut_memory_ = VK_NULL_HANDLE;
    VkImageView material_lut_view_ = VK_NULL_HANDLE;
    VkImage neutral_light_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation neutral_light_memory_ = VK_NULL_HANDLE;
    VkImageView neutral_light_view_ = VK_NULL_HANDLE;
    VkImageView placeholder_view_ = VK_NULL_HANDLE;
    VkImageView neutral_black_view_ = VK_NULL_HANDLE;
    VkImageView neutral_black_array_view_ = VK_NULL_HANDLE;
    VkImage neutral_environment_image_ = VK_NULL_HANDLE;
    R5VulkanAllocation neutral_environment_memory_ = VK_NULL_HANDLE;
    VkImageView neutral_environment_view_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties physical_device_properties_ = {};
    std::vector<MeshResource> meshes_;
    std::vector<std::uint32_t> retired_mesh_generations_;
    std::vector<RetiredGeometry> retired_geometry_;
    std::vector<TextureResource> textures_;
    R5SampledImageStreamingLedger sampled_image_ledger_;
    R5SampledImageStagingLayout sampled_image_staging_layout_;
    std::vector<SampledImageStagingChunk> sampled_image_staging_chunks_;
    std::uint32_t sampled_image_staging_idle_frames_ = 0;
    std::vector<PendingTextureUpload> pending_texture_uploads_;
    // The upload thread fills images of these textures without the lock.
    bool preparing_texture_upload_ = false;
    // Of those that have no memory yet.
    std::atomic<std::uint64_t> preparing_texture_bytes_ = 0;
    std::vector<SampledImageUploadBatch> submitted_texture_uploads_;
    std::vector<RetiredTextureResource> retired_textures_;
    std::vector<RetiredDescriptorSets> retired_texture_descriptor_sets_;
    VkSemaphore graphics_timeline_ = VK_NULL_HANDLE;
    std::uint64_t next_graphics_timeline_value_ = 1;
    std::uint64_t last_graphics_timeline_value_ = 0;
    mutable std::mutex sampled_image_streaming_mutex_;
    std::condition_variable sampled_image_streaming_wake_;
    std::thread sampled_image_upload_thread_;
    bool sampled_image_upload_stop_ = false;
    std::atomic<bool> upload_device_lost_ = false;
    std::mutex graphics_queue_mutex_;
    std::vector<SampledOpaqueMaterialResource> sampled_opaque_materials_;
    std::array<DynamicUploadFrame, FramesInFlight> dynamic_uploads_ = {};
    R5CanonicalGeometryArena canonical_geometry_arena_;
    std::array<GameplayUploadFrame, FramesInFlight> gameplay_uploads_ = {};
    std::array<SkinnedVertexBuffer, FramesInFlight> skinned_vertices_ = {};
    std::vector<R5GpuSkinBatch> skin_batches_;
    // The draws and the grass of the scene as the shaders read them.
    std::vector<R5GpuDrawRecord> gpu_draws_;
    std::vector<R5GpuGrassBatch> gpu_grass_batches_;
    std::vector<R5GpuGrassRun> grass_runs_;
    // By mesh and palette. A surface can have more than one draw.
    struct SkinnedGeometry
    {
        std::uint32_t geometry_index = 0;
        std::size_t first_batch = 0;
        std::size_t end_batch = 0;
    };
    std::unordered_map<std::uint64_t, SkinnedGeometry> skinned_geometries_;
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
    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    WorldPipelineResource bootstrap_world_pipeline_;
    WorldPipelineResource bootstrap_sampled_opaque_pipeline_;
    std::array<UiPipelineResource, 2> ui_pipelines_ = {};
    std::vector<VkCommandBuffer> command_buffers_;
    std::vector<VkFence> image_in_flight_;
    std::vector<VkSemaphore> render_finished_;
    std::vector<VkFence> present_fences_;
    std::vector<bool> present_fence_pending_;

    std::array<FrameSync, FramesInFlight> frames_ = {};
    // For each image of the swapchain.
    std::array<std::vector<R5RenderGraphExecutionCache>, FramesInFlight> resolved_graphs_;
    // The images that the descriptors of a frame slot show.
    struct WrittenImages
    {
        std::uint64_t graph = 0;
        std::uint64_t textures = 0;
        std::vector<VkImageView> views;

        bool operator==(const WrittenImages&) const = default;
    };
    std::array<WrittenImages, FramesInFlight> written_images_;
    // Counts the textures that got an image, because a new view can have the handle of an
    // old one.
    std::uint64_t texture_images_ = 0;
    std::array<FrameProfileSample, FramesInFlight> frame_profiles_ = {};
    std::array<FrameProfileMetric,
        static_cast<std::size_t>(FrameProfileStage::Count)>
        frame_profile_cpu_ = {};
    std::vector<FrameProfileNodeMetric> frame_profile_nodes_;
    std::uint64_t frame_profile_samples_ = 0;
    R5CaptureReadback capture_readback_;
    std::vector<CapturedImage> captured_images_;
    bool capture_requested_ = false;
    bool capture_ready_ = false;
    FrameStatisticsSnapshot frame_statistics_;
    bool frame_profile_gpu_enabled_ = false;
    bool measure_passes_ = true;
    std::uint32_t timestamp_valid_bits_ = 0;
    // The clock of the GPU now, as the device writes it and in nanoseconds since
    // the first call of synchronize_profiler_clock().
    std::uint64_t profiler_timestamp_ = 0;
    std::int64_t profiler_nanoseconds_ = 0;
    std::uint32_t frame_index_ = 0;
    std::uint32_t image_index_ = 0;
    FrameWindowState frame_window_state_ = {};
    bool frame_acquired_ = false;
    bool frame_aborted_ = false;
    bool gameplay_published_ = false;
    std::uint64_t gameplay_frames_drawn_ = 0;
    std::array<R5CaptureReadback, FramesInFlight> sun_views_;
    bool sun_wanted_ = true;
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
    bool texture_memory_reported_ = false;
    std::uint64_t (*available_system_memory_)() noexcept = r5_available_system_memory;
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
