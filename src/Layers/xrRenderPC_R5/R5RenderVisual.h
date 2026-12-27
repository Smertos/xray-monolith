#pragma once

#include "../../Include/xrRender/ParticleCustom.h"
#include "../../Include/xrRender/RenderVisual.h"
#include "../../xrEngine/vis_common.h"
#include "R5DrawPacket.h"
#include "R5ParticleDefinitions.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class R5RenderInterface;

struct R5LodVertex
{
    Fvector position;
    Fvector2 texcoord;
    u32 rgb_hemi = 0;
    u8 sun = 0;
    u8 padding[3] = {};
};

struct R5LodFacet
{
    std::array<R5LodVertex, 4> vertices;
    Fvector normal;
};

namespace xray::render::r5
{
struct GeometryOwnerToken
{
    std::uint64_t identity = 0;
    std::uint32_t generation = 0;
};

constexpr bool operator==(GeometryOwnerToken left, GeometryOwnerToken right) noexcept
{
    return left.identity == right.identity && left.generation == right.generation;
}

constexpr bool operator!=(GeometryOwnerToken left, GeometryOwnerToken right) noexcept { return !(left == right); }
constexpr bool valid_owner_token(GeometryOwnerToken token) noexcept
{
    return token.identity != 0 && token.generation != 0;
}

class SampledOpaqueMaterialRecord final
{
public:
    SampledOpaqueMaterialRecord(const SampledOpaqueMaterialRecord&) = delete;
    SampledOpaqueMaterialRecord& operator=(const SampledOpaqueMaterialRecord&) = delete;

    GeometryOwnerToken owner() const noexcept;
    std::size_t registry_index() const noexcept;
    SampledOpaqueMaterialHandle handle() const noexcept;
    TextureHandle texture() const noexcept;
    TextureHandle lightmap() const noexcept;
    WorldPipelineHandle pipeline() const noexcept;
    const SampledImageInfo& image() const noexcept;

private:
    friend class ::R5RenderInterface;

    SampledOpaqueMaterialRecord(GeometryOwnerToken owner, std::size_t registry_index,
        SampledOpaqueMaterialHandle handle, TextureHandle texture, TextureHandle lightmap, WorldPipelineHandle pipeline,
        const SampledImageInfo& image) noexcept;

    const GeometryOwnerToken owner_;
    const std::size_t registry_index_;
    const SampledOpaqueMaterialHandle handle_;
    const TextureHandle texture_;
    const TextureHandle lightmap_;
    const WorldPipelineHandle pipeline_;
    const SampledImageInfo image_;
};

class GeometryRecord final
{
public:
    GeometryRecord(const GeometryRecord&) = delete;
    GeometryRecord& operator=(const GeometryRecord&) = delete;

    GeometryOwnerToken owner() const noexcept;
    std::size_t registry_index() const noexcept;
    MeshHandle mesh() const noexcept;
    WorldPipelineHandle pipeline() const noexcept;
    WorldDrawKind draw_kind() const noexcept;
    WorldTopology topology() const noexcept;
    SampledOpaqueMaterialHandle material_handle() const noexcept;
    const std::shared_ptr<const SampledOpaqueMaterialRecord>& material() const noexcept;
    const GeometrySlice& slice() const noexcept;
    const GeometryBounds& bounds() const noexcept;

private:
    friend class ::R5RenderInterface;

    GeometryRecord(GeometryOwnerToken owner, std::size_t registry_index,
        MeshHandle mesh, WorldPipelineHandle pipeline,
        const GeometrySlice& slice, const GeometryBounds& bounds) noexcept;
    GeometryRecord(GeometryOwnerToken owner, std::size_t registry_index, MeshHandle mesh,
        std::shared_ptr<const SampledOpaqueMaterialRecord> material,
        const GeometrySlice& slice, const GeometryBounds& bounds) noexcept;

    const GeometryOwnerToken owner_;
    const std::size_t registry_index_;
    const MeshHandle mesh_;
    const WorldPipelineHandle pipeline_;
    const WorldDrawKind draw_kind_;
    const WorldTopology topology_ = WorldTopology::TriangleList;
    const std::shared_ptr<const SampledOpaqueMaterialRecord> material_;
    const GeometrySlice slice_;
    const GeometryBounds bounds_;
};
} // namespace xray::render::r5

class R5RenderVisual : public IRenderVisual, public IParticleCustom
{
public:
    R5RenderVisual(R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token,
        std::shared_ptr<const xray::render::r5::GeometryRecord> geometry) noexcept;
    ~R5RenderVisual() override;

    R5RenderVisual(const R5RenderVisual&) = delete;
    R5RenderVisual& operator=(const R5RenderVisual&) = delete;

    vis_data& _BCL getVisData() override;
    u32 getType() override;
    u32 visual_type() const noexcept;

    void OnDeviceCreate() override;
    void OnDeviceDestroy() override;
    void UpdateParent(const Fmatrix& transform, const Fvector& velocity, BOOL transform_particles) override;
    void OnFrame(u32 elapsed_ms) override;
    void Play() override;
    void Stop(BOOL deferred_stop = TRUE) override;
    BOOL IsPlaying() override;
    u32 ParticlesCount() override;
    float GetTimeLimit() override;
    const shared_str Name() override;
    void SetHudMode(BOOL hud) override;
    BOOL GetHudMode() override;
    void SetShaderTexture(LPCSTR shader, LPCSTR texture) override;
    void ResetShaderTexture() override;
#ifdef DEBUG
    shared_str _BCL getDebugName() override;
#endif

    R5RenderInterface& owner() const noexcept;
    xray::render::r5::GeometryOwnerToken owner_token() const noexcept;
    const std::shared_ptr<const xray::render::r5::GeometryRecord>& geometry() const noexcept;
    const shared_str& shader_identity() const noexcept;
    const shared_str& texture_identity() const noexcept;
    bool belongs_to(const R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token) const noexcept;

protected:
    R5RenderVisual(R5RenderInterface& owner, xray::render::r5::GeometryOwnerToken owner_token,
        u32 type, const xray::render::r5::GeometryBounds& bounds) noexcept;
    const std::vector<R5RenderVisual*>& child_visuals() const noexcept;
    const vis_data& visibility_data() const noexcept;
    // Undoes what an earlier user changed, before a pooled model is handed out again.
    virtual void restore_spawn_state();

private:
    friend class R5RenderInterface;

    bool release_geometry(const R5RenderInterface& owner,
        xray::render::r5::GeometryOwnerToken owner_token) noexcept;
    void detach_owner() noexcept;
    void remember_spawn_state() noexcept;
    bool compile_particle_effect(
        xray::render::r5::ParticleEffectDefinition* definition) noexcept;

    R5RenderInterface* owner_ = nullptr;
    xray::render::r5::GeometryOwnerToken owner_token_;
    std::shared_ptr<const xray::render::r5::GeometryRecord> geometry_;
    xray::render::r5::MeshHandle deferred_static_lmh_mesh_;
    xray::render::r5::GeometrySlice deferred_static_lmh_slice_;
    xray::render::r5::MeshHandle tree_mesh_;
    xray::render::r5::GeometrySlice tree_slice_;
    std::vector<xray::render::r5::GeometrySlice> tree_lods_;
    std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord> tree_material_;
    Fmatrix tree_transform_ = {};
    float tree_color_scale_[5] = {};
    float tree_color_bias_[5] = {};
    bool tree_static_ = false;
    std::array<R5LodFacet, 8> lod_facets_ = {};
    float lod_factor_ = 0.f;
    std::shared_ptr<const xray::render::r5::SampledOpaqueMaterialRecord>
        lod_material_;
    std::vector<R5RenderVisual*> children_;
    std::vector<u32> linked_child_ids_;
    shared_str shader_identity_;
    shared_str texture_identity_;
    shared_str default_shader_identity_;
    shared_str default_texture_identity_;
    bool shader_override_ = false;
    bool texture_override_ = false;
    shared_str particle_name_;
    xray::render::r5::ParticleEffectDefinition* particle_definition_ = nullptr;
    Fmatrix particle_parent_ = {};
    Fvector particle_velocity_ = {};
    u32 particle_elapsed_ms_ = 0;
    s32 particle_step_remainder_ms_ = 0;
    float particle_time_limit_ = 0.f;
    float particle_group_time_limit_ = -1.f;
    int particle_effect_handle_ = -1;
    int particle_action_list_handle_ = -1;
    u32 type_ = 0;
    bool owns_children_ = false;
    bool particle_device_created_ = false;
    BOOL particle_playing_ = FALSE;
    BOOL particle_transform_ = FALSE;
    BOOL particle_deferred_stop_ = FALSE;
    BOOL particle_hud_ = FALSE;
    vis_data visibility_ = {};
    vis_data spawn_visibility_ = {};
    Flags16 spawn_flags_ = {};
};
