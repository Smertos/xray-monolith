#pragma once

#include "../../xrEngine/Render.h"
#include "R5DrawPacket.h"
#include "R5RenderVisual.h"

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <memory>
#include <vector>

class R5ControlledRenderable;
class R5RenderDeviceRender;

namespace xray::render::r5
{
class ParticleEffect;
struct R5CapturedDraws;
struct R5CapturedShadowMap;
struct FrameLight;
struct R5SpotProjection;
struct R5MovingCaster;
struct R5GameplayDrawInput;
struct SkeletalSourceGeometryRecord;
enum class WorldQueuePhase : std::uint8_t
{
    Idle,
    Collecting,
    Sealed,
    Consumed,
};
} // namespace xray::render::r5

class ISpatial;

class R5SkeletalVisual;
class R5RenderInterface final : public IRender_interface
{
public:
    explicit R5RenderInterface(R5RenderDeviceRender& device);
    ~R5RenderInterface() override;

    GenerationLevel get_generation() override;
    bool is_sun_static() override;
    DWORD get_dx_level() override;
    void create() override;
    void destroy() override;
    void reset_begin() override;
    void reset_end() override;
    void level_Load(IReader*) override;
    void level_Unload() override;
    HRESULT shader_compile(LPCSTR, DWORD const*, UINT, LPCSTR, LPCSTR, DWORD, void*&) override;
    LPCSTR getShaderPath() override;
    IRender_Sector* getSector(int) override;
    IRenderVisual* getVisual(int) override;
    IRender_Sector* detectSector(const Fvector&) override;
    IRender_Target* getTarget() override;
    void set_Transform(Fmatrix*) override;
    void set_HUD(BOOL) override;
    BOOL get_HUD() override;
    void set_CamAttached(BOOL) override;
    BOOL get_CamAttached() override;
    void set_Invisible(BOOL) override;
    // No renderer flush() caller exists in the current engine sources. Preserve the
    // legacy override without assigning queue-seal or queue-consume semantics to it.
    void flush() override;
    void set_Object(IRenderable*) override;
    void add_Occluder(Fbox2&) override;
    void add_Visual(IRenderVisual*) override;
    void add_Geometry(IRenderVisual*) override;
    void add_StaticWallmark(const wm_shader&, const Fvector&, float, CDB::TRI*, Fvector*) override;
    void add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*, float, bool, bool) override;
    void add_StaticWallmark(IWallMarkArray*, const Fvector&, float, CDB::TRI*, Fvector*, float, bool, float) override;
    void clear_static_wallmarks() override;
    void add_SkeletonWallmark(const Fmatrix*, IKinematics*, IWallMarkArray*, const Fvector&, const Fvector&, float,
        float, bool) override;
    IRender_ObjectSpecific* ros_create(IRenderable*) override;
    void ros_destroy(IRender_ObjectSpecific*&) override;
    IRender_Light* light_create() override;
    void light_destroy(IRender_Light* light) override;
    IRender_Glow* glow_create() override;
    IRenderVisual* model_CreateParticles(LPCSTR) override;
    IRenderVisual* model_Create(LPCSTR, IReader*) override;
    IRenderVisual* model_CreateChild(LPCSTR, IReader*) override;
    IRenderVisual* model_Duplicate(IRenderVisual*) override;
    void model_Delete(IRenderVisual*&, BOOL) override;
    void model_Logging(BOOL) override;
    void models_Prefetch() override;
    void models_PrefetchOne(LPCSTR, bool) override;
    void models_Expect(LPCSTR name) override;
    void models_Clear(BOOL) override;
    bool models_Exists(LPCSTR) override;
    void TakeScreenshot(LPCSTR, Fvector2, DxEncoding) override;
    BOOL occ_visible(vis_data&) override;
    BOOL occ_visible(Fbox&) override;
    BOOL occ_visible(sPoly&) override;
    void Calculate() override;
    void Render() override;
    void Screenshot(ScreenshotMode, LPCSTR) override;
    void Screenshot(ScreenshotMode, CMemoryWriter&) override;
    void ScreenshotAsyncBegin() override;
    void ScreenshotAsyncEnd(CMemoryWriter&) override;
    void rmNear() override;
    void rmFar() override;
    void rmNormal() override;
    u32 memory_usage() override;
    u32 active_phase() override;
    // For empty persistent resources: the exposure starts again, and the shadow maps of
    // lamps and the maps of the rain are drawn again.
    void forget_previous_frames() noexcept;
    // Remembers which objects the next frame draws, for a capture.
    void capture_draws();
    std::vector<xray::render::r5::R5CapturedDraws> take_captured_draws(
        std::vector<xray::render::r5::R5CapturedShadowMap>* shadow_maps = nullptr);
    bool FrameStatistics(CGameFont*) override;
    void RenderToTarget(RRT) override;

    void set_view_projection(const Fmatrix& view, const Fmatrix& projection);
    void set_previous_view_projection(const Fmatrix& view, const Fmatrix& projection);
    bool ready() const noexcept;
    bool drain_released_resources() noexcept;
    // How long after a level load the textures of the last level stay.
    void set_texture_retention(std::chrono::milliseconds delay) noexcept;
    // Whether nothing is loading any more that the next frames show.
    bool ready_to_show() const;
    bool install_bootstrap_sampled_opaque(const void* dds_bytes, std::size_t dds_size) noexcept;

    xray::render::r5::GeometryOwnerToken geometry_owner_token() const noexcept;
    xray::render::r5::MeshHandle create_static_mesh(
        const xray::render::r5::StaticMeshData& mesh) noexcept;
    bool destroy_static_mesh(xray::render::r5::MeshHandle& mesh) noexcept;
    xray::render::r5::MeshHandle create_skinned_mesh(
        const xray::render::r5::SkeletalSourceGeometryRecord& source) noexcept;
    // Frees the mesh when no frame uses it any more.
    void release_skinned_mesh(xray::render::r5::MeshHandle mesh) noexcept;
    std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord> publish_sampled_opaque_material(
        xray::render::r5::SampledOpaqueMaterialHandle handle,
        xray::render::r5::TextureHandle texture,
        xray::render::r5::TextureHandle lightmap,
        xray::render::r5::WorldPipelineHandle pipeline,
        const xray::render::r5::SampledImageInfo& image) noexcept;
    bool release_sampled_opaque_material(
        std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord>& material) noexcept;
    std::shared_ptr<const xray::render::r5::GeometryRecord> create_geometry_record(
        xray::render::r5::MeshHandle mesh, xray::render::r5::WorldPipelineHandle pipeline,
        const xray::render::r5::GeometrySlice& slice,
        const xray::render::r5::GeometryBounds& bounds) noexcept;
    std::shared_ptr<const xray::render::r5::GeometryRecord> create_sampled_opaque_geometry_record(
        xray::render::r5::MeshHandle mesh,
        std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord> material,
        const xray::render::r5::GeometrySlice& slice,
        const xray::render::r5::GeometryBounds& bounds) noexcept;
    bool release_geometry(std::shared_ptr<const xray::render::r5::GeometryRecord>& geometry) noexcept;
    R5RenderVisual* create_visual(std::shared_ptr<const xray::render::r5::GeometryRecord> geometry) noexcept;
    R5RenderVisual* duplicate_visual(const R5RenderVisual& visual) noexcept;
    bool destroy_visual(R5RenderVisual*& visual) noexcept;
    // Pools or destroys a model that the engine has given back.
    void retire_model(R5RenderVisual* visual, bool discard);
    void retire_queued_models();
    void destroy_pooled_models();

    xray::render::r5::WorldQueuePhase world_queue_phase() const noexcept;
    // reset: Idle/Consumed -> Collecting; seal: Collecting -> Sealed;
    // consume: Sealed -> Consumed. Invalid transitions fail without mutation.
    bool reset_world_queue() noexcept;
    // Admission validates ownership, generation, range, transform, flags, and
    // capacity before append; failure leaves the queue unchanged.
    bool collect_world_submission(const R5RenderVisual& visual,
        const xray::render::r5::Matrix4x4& model) noexcept;
    bool seal_world_queue() noexcept;
    bool consume_world_queue() noexcept;

protected:
    void ScreenshotImpl(ScreenshotMode, LPCSTR, CMemoryWriter*) override;

private:
    friend class R5ControlledRenderable;
    friend class R5RenderVisual;
    struct PreparedModel;

    bool abort_world_queue() noexcept;
    void fail_world_collection() noexcept;
    // Material whose base texture a spot light projects, or the invalid index.
    std::uint32_t light_texture_material(const std::string& name);
    // Selects the lights of the frame and gives shadow maps to them.
    void describe_draws();
    void describe_shadow_map(const xray::render::r5::FrameLight& light, std::size_t view,
        const xray::render::r5::R5SpotProjection& projection, std::uint32_t size,
        const char* drawn, bool with_level, const xray::render::r5::R5MovingCaster* moving);
    void prepare_local_lights();
    void load_occluders();
    void find_visible_sectors(const Fmatrix& view_projection, const CFrustum& frustum);
    bool sphere_visible(const Fsphere& sphere) const noexcept;
    bool object_visible(ISpatial* spatial);
    std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord> acquire_world_material(
        LPCSTR shader, LPCSTR texture, bool lod = false) noexcept;
    void report_material_fallback_once(LPCSTR shader, LPCSTR texture) noexcept;
    bool replace_visual_material(R5RenderVisual& visual,
        LPCSTR shader, LPCSTR texture) noexcept;
    bool load_detail_resources() noexcept;
    void unload_detail_resources() noexcept;
    bool load_rain_splash_resource() noexcept;
    void unload_rain_splash_resource() noexcept;
    void begin_grass();
    void collect_grass() noexcept;
    bool finish_grass(std::size_t maximum_shadows) noexcept;
    R5RenderVisual* load_visual(LPCSTR name, IReader& reader, bool level_visual) noexcept;
    // Runs beside the main thread. Leaves unusual models to create_model.
    PreparedModel prepare_model(const std::string& name,
        xray::render::r5::GeometryOwnerToken owner_token) noexcept;
    R5SkeletalVisual* publish_model(PreparedModel model);
    // Takes over at most one model that was prepared, with its materials and meshes.
    void connect_prepared_model();
    bool add_model_prototype(const std::string& canonical_name, R5RenderVisual* prototype);
    void load_surface(const xray::render::r5::SkeletalSourceGeometryRecord& source);
    // Returns null if the model cannot be loaded.
    R5RenderVisual* create_model(LPCSTR name, IReader* data);
    // A model that the game can use instead of one that cannot be loaded.
    R5RenderVisual* create_replacement_model(LPCSTR name);
    R5RenderVisual* create_hierarchy_visual(u32 type,
        const xray::render::r5::GeometryBounds& bounds) noexcept;
    R5RenderVisual* create_tree_visual(u32 type,
        const xray::render::r5::GeometryBounds& bounds) noexcept;
    // Leaves out a visual that cannot be drawn, so it does not cost the frame.
    void collect_visual_or_omit(R5RenderVisual* visual, const xray::render::r5::Matrix4x4& model,
        xray::render::r5::RenderDomain domain, u32 depth) noexcept;
    void collect_particles(const xray::render::r5::ParticleEffect& effect) noexcept;
    bool collect_visual_tree(R5RenderVisual& visual,
        const xray::render::r5::Matrix4x4& model,
        xray::render::r5::RenderDomain domain, u32 depth) noexcept;
    bool collect_visual_parts(R5RenderVisual& visual,
        const xray::render::r5::Matrix4x4& model,
        xray::render::r5::RenderDomain domain, u32 depth) noexcept;
    template <typename WalkChildren>
    bool collect_lod(R5RenderVisual& visual, const WalkChildren& walk_children) noexcept;
    bool collect_geometry(R5RenderVisual& visual, const xray::render::r5::Matrix4x4& model,
        xray::render::r5::RenderDomain domain) noexcept;
    void report_omitted_visual(const R5RenderVisual& visual) noexcept;
    // The two parts of a lamp's shadow map; see R5ShadowViewState. "Kept" does not depend on
    // the place of the camera, because the map stays while the camera moves.
    enum class LevelParts : std::uint8_t
    {
        All,
        Moving,
        Kept
    };
    // What a walk through the level looks for. Without a frustum, everything is inside.
    struct LevelView
    {
        const CFrustum* frustum = nullptr;
        u32 mask = 0;
        // Only what touches it, if there is one.
        const Fsphere* reach = nullptr;
        bool occlusion = false;
        LevelParts parts = LevelParts::All;
    };
    bool add_level_nodes(R5RenderVisual& visual, u32 depth);
    void prepare_level_walks();
    void collect_level_nodes(std::size_t first, std::size_t end, const LevelView& view) noexcept;
    bool collect_level_node(std::size_t index, const LevelView& view) noexcept;
    void add_static_wallmark(const shared_str& texture, const Fvector& contact, float size,
        CDB::TRI* triangle, const Fvector* vertices, float lifetime, bool ignore_range,
        float rotation) noexcept;
    void load_hemi_lights();
    void render_objects(const xr_vector<ISpatial*>& objects, bool seen);
    // Queues what the shadow maps need beyond the camera view. Returns the
    // number of objects.
    std::size_t collect_unseen_casters();
    // Queues what shelters the visible ground from the rain.
    void plan_rain_maps();
    bool sun_in_view() noexcept;
    void collect_rain_blockers();
    void collect_level_geometry(const LevelView& view);
    // Queues the level geometry in the view of the sun, and notes its objects.
    void collect_casters(const CFrustum& frustum);
    void collect_sun_casters();
    // Starts the frame for the light that reaches moving objects.
    void begin_object_lights(const xr_vector<ISpatial*>& visible);
    // An index into the object lights of the frame.
    std::uint32_t current_object_light();
    // Queues a surface of the frame's world queue for the sorted transparent pass.
    void append_transparent_surface(
        std::size_t index, const xray::render::r5::R5GameplayDrawInput& input);
    // The material of an effect sprite, kept until the level unloads. Null if the
    // texture cannot be loaded.
    std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord> effect_material(
        const shared_str& texture);
    // Loads what the engine announced through r5_request_effect_texture.
    void load_requested_effect_textures();
    // R5FixedEnvironmentImages, and the color maps that the game selects.
    void load_effect_images();
    // Sun, lens flares, and lightning.
    void append_sky_effects();
    void append_wallmark_inputs(std::vector<xray::render::r5::R5GameplayDrawInput>& inputs);
    bool collect_skeletal_visual(R5RenderVisual& visual,
        const xray::render::r5::Matrix4x4& model,
        xray::render::r5::RenderDomain domain) noexcept;

    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
