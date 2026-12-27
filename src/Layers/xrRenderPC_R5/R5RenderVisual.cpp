#include "../../xrEngine/stdafx.h"
#include "R5RenderVisual.h"

#include "../../xrEngine/Fmesh.h"
#include "../../xrParticles/psystem.h"
#include "R5RenderInterface.h"

#include <string>
#include <utility>

namespace xray::render::r5
{
SampledOpaqueMaterialRecord::SampledOpaqueMaterialRecord(GeometryOwnerToken owner,
    std::size_t registry_index, SampledOpaqueMaterialHandle handle, TextureHandle texture, TextureHandle lightmap,
    WorldPipelineHandle pipeline, const SampledImageInfo& image) noexcept
    : owner_(owner), registry_index_(registry_index), handle_(handle), texture_(texture), lightmap_(lightmap),
      pipeline_(pipeline), image_(image)
{
}

GeometryOwnerToken SampledOpaqueMaterialRecord::owner() const noexcept { return owner_; }
std::size_t SampledOpaqueMaterialRecord::registry_index() const noexcept { return registry_index_; }
SampledOpaqueMaterialHandle SampledOpaqueMaterialRecord::handle() const noexcept { return handle_; }
TextureHandle SampledOpaqueMaterialRecord::texture() const noexcept { return texture_; }
TextureHandle SampledOpaqueMaterialRecord::lightmap() const noexcept { return lightmap_; }
WorldPipelineHandle SampledOpaqueMaterialRecord::pipeline() const noexcept { return pipeline_; }
const SampledImageInfo& SampledOpaqueMaterialRecord::image() const noexcept { return image_; }

GeometryRecord::GeometryRecord(GeometryOwnerToken owner, std::size_t registry_index,
    MeshHandle mesh, WorldPipelineHandle pipeline,
    const GeometrySlice& slice, const GeometryBounds& bounds) noexcept
    : owner_(owner), registry_index_(registry_index), mesh_(mesh), pipeline_(pipeline),
      draw_kind_(WorldDrawKind::PositionColor),
      slice_(slice), bounds_(bounds)
{
}

GeometryRecord::GeometryRecord(GeometryOwnerToken owner, std::size_t registry_index, MeshHandle mesh,
    std::shared_ptr<const SampledOpaqueMaterialRecord> material,
    const GeometrySlice& slice, const GeometryBounds& bounds) noexcept
    : owner_(owner), registry_index_(registry_index), mesh_(mesh),
      pipeline_(material ? material->pipeline() : WorldPipelineHandle{}),
      draw_kind_(WorldDrawKind::SampledOpaque), material_(std::move(material)), slice_(slice), bounds_(bounds)
{
}

GeometryOwnerToken GeometryRecord::owner() const noexcept { return owner_; }
std::size_t GeometryRecord::registry_index() const noexcept { return registry_index_; }
MeshHandle GeometryRecord::mesh() const noexcept { return mesh_; }
WorldPipelineHandle GeometryRecord::pipeline() const noexcept { return pipeline_; }
WorldDrawKind GeometryRecord::draw_kind() const noexcept { return draw_kind_; }
WorldTopology GeometryRecord::topology() const noexcept { return topology_; }
SampledOpaqueMaterialHandle GeometryRecord::material_handle() const noexcept
{
    return material_ ? material_->handle() : SampledOpaqueMaterialHandle{};
}
const std::shared_ptr<const SampledOpaqueMaterialRecord>& GeometryRecord::material() const noexcept
{
    return material_;
}
const GeometrySlice& GeometryRecord::slice() const noexcept { return slice_; }
const GeometryBounds& GeometryRecord::bounds() const noexcept { return bounds_; }
} // namespace xray::render::r5

R5RenderVisual::R5RenderVisual(R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token,
    std::shared_ptr<const xray::render::r5::GeometryRecord> geometry) noexcept
    : owner_(&owner), owner_token_(owner_token), geometry_(std::move(geometry)), type_(MT_NORMAL)
{
    visibility_.clear();

    if (!geometry_ || geometry_->owner() != owner_token_)
        return;

    const xray::render::r5::GeometryBounds& bounds = geometry_->bounds();
    visibility_.sphere.P.set(bounds.sphere_center[0], bounds.sphere_center[1], bounds.sphere_center[2]);
    visibility_.sphere.R = bounds.sphere_radius;
    visibility_.box.set(bounds.box_min[0], bounds.box_min[1], bounds.box_min[2],
        bounds.box_max[0], bounds.box_max[1], bounds.box_max[2]);
}

R5RenderVisual::R5RenderVisual(R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token, u32 type,
    const xray::render::r5::GeometryBounds& bounds) noexcept
    : owner_(&owner), owner_token_(owner_token), type_(type)
{
    visibility_.clear();
    visibility_.sphere.P.set(bounds.sphere_center[0], bounds.sphere_center[1], bounds.sphere_center[2]);
    visibility_.sphere.R = bounds.sphere_radius;
    visibility_.box.set(bounds.box_min[0], bounds.box_min[1], bounds.box_min[2],
        bounds.box_max[0], bounds.box_max[1], bounds.box_max[2]);
}

R5RenderVisual::~R5RenderVisual()
{
    if (particle_effect_handle_ >= 0)
        PAPI::ParticleManager()->DestroyEffect(particle_effect_handle_);
    if (particle_action_list_handle_ >= 0)
        PAPI::ParticleManager()->DestroyActionList(particle_action_list_handle_);
}

vis_data& R5RenderVisual::getVisData() { return visibility_; }
u32 R5RenderVisual::getType() { return type_; }
u32 R5RenderVisual::visual_type() const noexcept { return type_; }

void R5RenderVisual::OnDeviceCreate() { particle_device_created_ = true; }
void R5RenderVisual::OnDeviceDestroy() { particle_device_created_ = false; }
void R5RenderVisual::UpdateParent(
    const Fmatrix& transform, const Fvector& velocity, BOOL transform_particles)
{
    particle_parent_ = transform;
    particle_velocity_ = velocity;
    particle_transform_ = transform_particles;
    for (R5RenderVisual* child : children_)
    {
        if (child)
            child->UpdateParent(transform, velocity, transform_particles);
    }
    if (particle_action_list_handle_ >= 0 && !particle_transform_)
        PAPI::ParticleManager()->Transform(particle_action_list_handle_, transform, velocity);
}
void R5RenderVisual::OnFrame(u32 elapsed_ms)
{
    for (R5RenderVisual* child : children_)
    {
        if (child)
            child->OnFrame(elapsed_ms);
    }
    if (!children_.empty())
    {
        Fbox bounds;
        bounds.invalidate();
        for (R5RenderVisual* child : children_)
        {
            if (child && child->visibility_.box.is_valid())
                bounds.merge(child->visibility_.box);
        }
        if (bounds.is_valid())
        {
            visibility_.box = bounds;
            visibility_.box.getsphere(
                visibility_.sphere.P, visibility_.sphere.R);
        }
    }
    if (!particle_playing_ || !particle_definition_ ||
        particle_effect_handle_ < 0 || particle_action_list_handle_ < 0)
        return;
    particle_elapsed_ms_ += elapsed_ms;
    particle_step_remainder_ms_ += static_cast<s32>(elapsed_ms);
    const u32 step_ms = particle_definition_->update_step_ms;
    const float step_seconds = particle_definition_->update_step_seconds;
    int step_count = step_ms == 0 ? 0 : particle_step_remainder_ms_ / step_ms;
    if (step_ms != 0)
        particle_step_remainder_ms_ %= step_ms;
    step_count = std::clamp(step_count, 0, 3);
    for (; step_count != 0; --step_count)
    {
        if (particle_definition_->flags.is(
                xray::render::r5::ParticleEffectDefinition::TimeLimit) &&
            !particle_deferred_stop_)
        {
            particle_time_limit_ -= step_seconds;
            if (particle_time_limit_ < 0.f)
            {
                particle_time_limit_ = particle_definition_->time_limit;
                Stop(TRUE);
                break;
            }
        }
        PAPI::ParticleManager()->Update(
            particle_effect_handle_, particle_action_list_handle_, step_seconds);
        PAPI::Particle* particles = nullptr;
        u32 particle_count = 0;
        PAPI::ParticleManager()->GetParticles(
            particle_effect_handle_, particles, particle_count);
        if (particle_definition_->flags.is(
                xray::render::r5::ParticleEffectDefinition::Framed |
                xray::render::r5::ParticleEffectDefinition::Animated))
        {
            particle_definition_->animate(
                particles, particle_count, step_seconds);
        }
        if (particle_count != 0)
        {
            visibility_.box.invalidate();
            float maximum_size = 0.f;
            for (u32 index = 0; index != particle_count; ++index)
            {
                const PAPI::Particle& particle = particles[index];
                visibility_.box.modify(
                    Fvector{particle.pos.x, particle.pos.y, particle.pos.z});
                maximum_size = std::max({maximum_size, particle.size.x,
                    particle.size.y, particle.size.z});
            }
            visibility_.box.grow(maximum_size);
            visibility_.box.getsphere(
                visibility_.sphere.P, visibility_.sphere.R);
        }
        if (particle_deferred_stop_ && particle_count == 0)
        {
            particle_playing_ = FALSE;
            particle_deferred_stop_ = FALSE;
            break;
        }
    }
}
void R5RenderVisual::Play()
{
    particle_elapsed_ms_ = 0;
    particle_step_remainder_ms_ = 0;
    particle_deferred_stop_ = FALSE;
    particle_playing_ = TRUE;
    for (R5RenderVisual* child : children_)
    {
        if (child)
            child->Play();
    }
    if (particle_effect_handle_ >= 0 && particle_action_list_handle_ >= 0)
    {
        PAPI::ParticleManager()->PlayEffect(
            particle_effect_handle_, particle_action_list_handle_);
    }
}
void R5RenderVisual::Stop(BOOL deferred_stop)
{
    for (R5RenderVisual* child : children_)
    {
        if (child)
            child->Stop(deferred_stop);
    }
    if (particle_effect_handle_ >= 0 && particle_action_list_handle_ >= 0)
    {
        PAPI::ParticleManager()->StopEffect(particle_effect_handle_,
            particle_action_list_handle_, deferred_stop);
    }
    particle_deferred_stop_ = deferred_stop;
    if (!deferred_stop)
        particle_playing_ = FALSE;
}
BOOL R5RenderVisual::IsPlaying() { return particle_playing_; }
u32 R5RenderVisual::ParticlesCount()
{
    u32 count = particle_effect_handle_ >= 0 ?
        PAPI::ParticleManager()->GetParticlesCount(particle_effect_handle_) : 0u;
    for (R5RenderVisual* child : children_)
    {
        if (child)
            count += child->ParticlesCount();
    }
    return count;
}
float R5RenderVisual::GetTimeLimit()
{
    if (!children_.empty())
        return particle_group_time_limit_;
    if (!particle_definition_ ||
        !particle_definition_->flags.is(
            xray::render::r5::ParticleEffectDefinition::TimeLimit))
    {
        return -1.f;
    }
    return particle_definition_->time_limit;
}
const shared_str R5RenderVisual::Name() { return particle_name_; }
void R5RenderVisual::SetHudMode(BOOL hud) { particle_hud_ = hud; }
BOOL R5RenderVisual::GetHudMode() { return particle_hud_; }

bool R5RenderVisual::compile_particle_effect(
    xray::render::r5::ParticleEffectDefinition* definition) noexcept
{
    if (!definition || !definition->flags.is(
            xray::render::r5::ParticleEffectDefinition::Sprite))
        return false;
    particle_effect_handle_ = PAPI::ParticleManager()->CreateEffect(1);
    particle_action_list_handle_ = PAPI::ParticleManager()->CreateActionList();
    if (particle_effect_handle_ < 0 || particle_action_list_handle_ < 0)
        return false;
    IReader actions(definition->actions.data(), static_cast<int>(definition->actions.size()));
    PAPI::ParticleManager()->LoadActions(particle_action_list_handle_, actions);
    PAPI::ParticleManager()->SetMaxParticles(
        particle_effect_handle_, definition->max_particles);
    particle_definition_ = definition;
    particle_name_ = definition->name;
    particle_time_limit_ = definition->time_limit;
    particle_parent_.identity();
    return true;
}

void R5RenderVisual::SetShaderTexture(LPCSTR shader, LPCSTR texture)
{
    if (!owner_)
        return;
    shared_str candidate_shader = shader_identity_;
    shared_str candidate_texture = texture_identity_;
    bool shader_override = shader_override_;
    bool texture_override = texture_override_;
    bool no_shadow = flags.is(IRenderVisualFlags::eNoShadow);
    try
    {
        if (shader && shader[0])
        {
            std::string value(shader);
            const std::size_t marker = value.find("$no_shadows");
            no_shadow = marker != std::string::npos;
            if (no_shadow)
                value.erase(marker, sizeof("$no_shadows") - 1);
            if (!value.empty())
            {
                candidate_shader = value.c_str();
                shader_override = true;
            }
        }
        if (texture && texture[0])
        {
            candidate_texture = texture;
            texture_override = true;
        }
    }
    catch (...)
    {
        return;
    }
    if (!owner_->replace_visual_material(*this, *candidate_shader, *candidate_texture))
        return;
    shader_identity_ = candidate_shader;
    texture_identity_ = candidate_texture;
    shader_override_ = shader_override;
    texture_override_ = texture_override;
    flags.set(IRenderVisualFlags::eNoShadow, no_shadow ? TRUE : FALSE);
}

void R5RenderVisual::ResetShaderTexture()
{
    if (!owner_ ||
        (!shader_override_ && !texture_override_ &&
            shader_identity_.equal(default_shader_identity_) &&
            texture_identity_.equal(default_texture_identity_)))
    {
        return;
    }
    if (!owner_->replace_visual_material(
            *this, *default_shader_identity_, *default_texture_identity_))
    {
        return;
    }
    shader_identity_ = default_shader_identity_;
    texture_identity_ = default_texture_identity_;
    shader_override_ = false;
    texture_override_ = false;
    flags.set(IRenderVisualFlags::eNoShadow, FALSE);
}

#ifdef DEBUG
shared_str R5RenderVisual::getDebugName() { return "R5 leaf visual"; }
#endif

R5RenderInterface& R5RenderVisual::owner() const noexcept
{
    R_ASSERT(owner_);
    return *owner_;
}

xray::render::r5::GeometryOwnerToken R5RenderVisual::owner_token() const noexcept
{
    return owner_token_;
}

const std::shared_ptr<const xray::render::r5::GeometryRecord>& R5RenderVisual::geometry() const noexcept
{
    return geometry_;
}

const shared_str& R5RenderVisual::shader_identity() const noexcept { return shader_identity_; }
const shared_str& R5RenderVisual::texture_identity() const noexcept { return texture_identity_; }
const std::vector<R5RenderVisual*>& R5RenderVisual::child_visuals() const noexcept { return children_; }
const vis_data& R5RenderVisual::visibility_data() const noexcept { return visibility_; }

bool R5RenderVisual::belongs_to(const R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token) const noexcept
{
    if (owner_ != &owner || owner_token_ != owner_token ||
        !xray::render::r5::valid_owner_token(owner_token_))
    {
        return false;
    }
    if (geometry_)
        return geometry_->owner() == owner_token_;
    if ((type_ == MT_TREE_ST || type_ == MT_TREE_PM) &&
        xray::render::r5::valid_handle_value(tree_mesh_) && tree_material_)
    {
        return tree_mesh_.owner == tree_material_->handle().owner &&
            tree_material_->owner() == owner_token_;
    }
    return type_ == MT_HIERRARHY || type_ == MT_LOD || type_ == MT_PARTICLE_EFFECT ||
        type_ == MT_SKELETON_ANIM || type_ == MT_SKELETON_GEOMDEF_PM ||
        type_ == MT_SKELETON_GEOMDEF_ST || type_ == MT_SKELETON_RIGID;
}

bool R5RenderVisual::release_geometry(const R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token) noexcept
{
    if (!belongs_to(owner, owner_token))
        return false;

    geometry_.reset();
    tree_material_.reset();
    lod_material_.reset();
    children_.clear();
    linked_child_ids_.clear();
    particle_name_ = nullptr;
    particle_playing_ = FALSE;
    particle_device_created_ = false;
    visibility_.clear();
    return true;
}

void R5RenderVisual::remember_spawn_state() noexcept
{
    spawn_visibility_ = visibility_;
    spawn_flags_ = flags;
    for (R5RenderVisual* child : children_)
        child->remember_spawn_state();
}

void R5RenderVisual::restore_spawn_state()
{
    ResetShaderTexture();
    visibility_ = spawn_visibility_;
    flags = spawn_flags_;
    for (R5RenderVisual* child : children_)
        child->restore_spawn_state();
}

void R5RenderVisual::detach_owner() noexcept
{
    owner_ = nullptr;
    owner_token_ = {};
}
