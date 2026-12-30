#pragma once

#include "../../Include/xrRender/RenderDeviceRender.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>

class IRender_Target;

namespace xray
{
namespace platform { class PlatformRuntime; }
namespace render::r5
{
enum class R4MaterialRecipe : std::uint8_t;
struct R4SurfaceLighting;
struct R4MaterialTextures;
struct FrameStatisticsSnapshot;
struct IndexedDraw;
struct GeometrySlice;
struct R5GameplaySceneSnapshot;
struct R5GpuSkinnedVertex;
struct R5GameplayEnvironmentImages;
struct R5PreparedSampledImage;
struct R5SunQualitySettings;
struct MainPassCompatibility;
struct SampledImageInfo;
struct StaticMeshData;
struct TextureImageDescription;
struct MeshHandle;
struct SampledOpaqueMaterialHandle;
struct TextureHandle;
struct WorldPipelineCompatibility;
struct WorldPipelineHandle;
}
}
namespace xray::profiler
{
class GpuClockFiles;
}

// r2_sun_quality and -smap.
xray::render::r5::R5SunQualitySettings r5_selected_sun_quality();

class R5RenderDeviceRender final : public IRenderDeviceRender
{
public:
    explicit R5RenderDeviceRender(xray::platform::PlatformRuntime& platform);
    ~R5RenderDeviceRender() override;

    void Copy(IRenderDeviceRender&) override;
    void setGamma(float) override;
    void setBrightness(float) override;
    void setContrast(float) override;
    void updateGamma() override;
    void OnDeviceDestroy(BOOL) override;
    void ValidateHW() override;
    void DestroyHW() override;
    void Reset(HWND, u32&, u32&, float&, float&) override;
    void SetupStates() override;
    void OnDeviceCreate(LPCSTR) override;
    void Create(HWND, u32&, u32&, float&, float&, bool) override;
    void SetupGPU(BOOL, BOOL, BOOL) override;
    void overdrawBegin() override;
    void overdrawEnd() override;
    void DeferredLoad(BOOL) override;
    void ResourcesDeferredUpload() override;
    void ResourcesDeferredUnload() override;
    void ResourcesGetMemoryUsage(u32&, u32&, u32&, u32&) override;
    void ResourcesDestroyNecessaryTextures() override;
    void ResourcesStoreNecessaryTextures() override;
    void ResourcesDumpMemoryUsage() override;
    void ResourcesPrefetchCreateTexture(LPCSTR) override;
    bool HWSupportsShaderYUV2RGB() override;
    DeviceState GetDeviceState() override;
    BOOL GetForceGPU_REF() override;
    u32 GetCacheStatPolys() override;
    void Begin() override;
    void Clear() override;
    void End() override;
    void ClearTarget() override;
    void SetCacheXform(Fmatrix&, Fmatrix&) override;
    void SetCacheXform_prev(Fmatrix&, Fmatrix&) override;
    void OnAssetsChanged() override;
    bool ReloadShaders() override;
    bool ReloadRenderGraph() override;
    bool CaptureFrame() override;
    bool ReadyToShow() override;
    void FinishWriting() override;
    void WaitBeforeInput() override;
    void request_gameplay_graph(bool gameplay) noexcept;
    // Frees the memory of the graph that is not in use.
    void forget_kept_graph() noexcept;

    xray::render::r5::MeshHandle create_static_mesh(const xray::render::r5::StaticMeshData& mesh) noexcept;
    xray::render::r5::MeshHandle create_skinned_mesh(
        std::span<const xray::render::r5::R5GpuSkinnedVertex> vertices,
        std::span<const std::uint32_t> indices) noexcept;
    bool destroy_mesh(xray::render::r5::MeshHandle mesh) noexcept;
    bool validate_geometry_slice(xray::render::r5::MeshHandle mesh,
        const xray::render::r5::GeometrySlice& slice) const noexcept;
    xray::render::r5::WorldPipelineHandle bootstrap_world_pipeline() const noexcept;
    xray::render::r5::WorldPipelineHandle bootstrap_sampled_opaque_pipeline() const noexcept;
    bool world_pipeline_compatibility(xray::render::r5::WorldPipelineHandle pipeline,
        xray::render::r5::WorldPipelineCompatibility& compatibility) const noexcept;
    xray::render::r5::MainPassCompatibility main_pass_compatibility() const noexcept;
    xray::render::r5::TextureHandle create_sampled_image(
        const xray::render::r5::TextureImageDescription& image) noexcept;
    xray::render::r5::TextureHandle reserve_sampled_image(
        const xray::render::r5::SampledImageInfo& anticipated) noexcept;
    bool enqueue_sampled_image(xray::render::r5::TextureHandle texture,
        xray::render::r5::R5PreparedSampledImage&& image) noexcept;
    bool fail_sampled_image(xray::render::r5::TextureHandle texture) noexcept;
    bool texture_memory_short(std::uint64_t bytes) const;
    std::uint64_t texture_bytes() const;
    std::vector<xray::render::r5::TextureHandle> reload_reduced_textures();
    bool destroy_sampled_image(xray::render::r5::TextureHandle texture) noexcept;
    bool sampled_image_info(xray::render::r5::TextureHandle texture,
        xray::render::r5::SampledImageInfo& info) const noexcept;
    bool sampled_image_ready(xray::render::r5::TextureHandle texture) const noexcept;
    bool sampled_image_loading(xray::render::r5::TextureHandle texture) const noexcept;
    bool sampled_images_loading() const noexcept;
    xray::render::r5::SampledOpaqueMaterialHandle create_sampled_opaque_material(
        xray::render::r5::TextureHandle texture,
        xray::render::r5::TextureHandle lightmap,
        xray::render::r5::R4MaterialRecipe recipe,
        const xray::render::r5::R4MaterialTextures& surface_textures,
        const xray::render::r5::R4SurfaceLighting& lighting) noexcept;
    bool destroy_sampled_opaque_material(
        xray::render::r5::SampledOpaqueMaterialHandle material) noexcept;
    bool retain_sampled_opaque_material(
        xray::render::r5::SampledOpaqueMaterialHandle material) noexcept;
    bool release_sampled_opaque_material(
        xray::render::r5::SampledOpaqueMaterialHandle material) noexcept;
    bool sampled_opaque_material_texture(xray::render::r5::SampledOpaqueMaterialHandle material,
        xray::render::r5::TextureHandle& texture) const noexcept;
    bool validate_indexed_draw(const xray::render::r5::IndexedDraw& draw) const noexcept;
    bool publish_gameplay_scene(
        xray::render::r5::R5GameplaySceneSnapshot& snapshot,
        const xray::render::r5::R5GameplayEnvironmentImages& environment) noexcept;
    void capture_ui() noexcept;
    void replay_captured_ui() noexcept;
    bool abort_frame() noexcept;
    bool recording_active() const noexcept;
    std::uint64_t gameplay_frames_drawn() const noexcept;
    std::uint64_t render_graphs_created() const noexcept;
    const xray::render::r5::FrameStatisticsSnapshot* frame_statistics() const noexcept;
    const xray::profiler::GpuClockFiles* gpu_clock_files() const noexcept;
    IRender_Target* render_target() noexcept;
    u32 render_target_width() const noexcept;
    u32 render_target_height() const noexcept;
    // Pixels of the scene, fewer than the screen has with r5_render_scale.
    std::array<u32, 2> scene_size() const noexcept;
    bool queue_screenshot(LPCSTR filename) noexcept;
    // Writes a picture of the game without its menu within the next frames.
    void queue_save_picture(LPCSTR path);
    void forget_save_picture() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
