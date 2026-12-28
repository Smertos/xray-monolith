#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.cdb4;
import xr.core;
import xr.r53;
import xr.r54;
import xr.r55;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5RenderVisual.h"

#include "../../xrEngine/Fmesh.h"
#include "../../xrEngine/IGame_Level.h"
#include "R5Particles.h"
#include "R5RenderInterface.h"
#endif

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

R5RenderVisual::~R5RenderVisual() = default;

vis_data& R5RenderVisual::getVisData() { return visibility_; }
u32 R5RenderVisual::getType() { return type_; }
u32 R5RenderVisual::visual_type() const noexcept { return type_; }

// Particles have no resources of the device.
void R5RenderVisual::OnDeviceCreate() {}
void R5RenderVisual::OnDeviceDestroy() {}
void R5RenderVisual::UpdateParent(
    const Fmatrix& transform, const Fvector& velocity, BOOL transform_particles)
{
    if (particles_)
        particles_->update_parent(transform, velocity, transform_particles != FALSE);
}

static bool find_particle_hit(const Fvector& origin, const Fvector& direction, float distance,
    bool objects, Fvector& normal)
{
    if (!g_pGameLevel)
        return false;
    CObjectSpace& space = g_pGameLevel->ObjectSpace;
    collide::rq_result result;
    if (!space.RayPick(origin, direction, distance,
            objects ? collide::rqtBoth : collide::rqtStatic, result, nullptr))
    {
        return false;
    }
    // R4 takes every object for a floor.
    normal.set(0.f, 1.f, 0.f);
    if (!result.O)
    {
        const CDB::TRI& triangle = space.GetStaticTris()[result.element];
        const Fvector* vertices = space.GetStaticVerts();
        normal.mknormal(vertices[triangle.verts[0]], vertices[triangle.verts[1]],
            vertices[triangle.verts[2]]);
    }
    return true;
}

void R5RenderVisual::OnFrame(u32 elapsed_ms)
{
    if (!particles_)
        return;
    particles_->on_frame(elapsed_ms, find_particle_hit);
    Fbox bounds = particles_->bounds();
    if (!bounds.is_valid())
        return;
    visibility_.box = bounds;
    visibility_.box.getsphere(visibility_.sphere.P, visibility_.sphere.R);
}
void R5RenderVisual::Play()
{
    if (particles_)
        particles_->play();
}
void R5RenderVisual::Stop(BOOL deferred_stop)
{
    if (particles_)
        particles_->stop(deferred_stop != FALSE);
}
BOOL R5RenderVisual::IsPlaying() { return particles_ && particles_->playing(); }
u32 R5RenderVisual::ParticlesCount() { return particles_ ? particles_->particle_count() : 0u; }
float R5RenderVisual::GetTimeLimit() { return particles_ ? particles_->time_limit() : -1.f; }
const shared_str R5RenderVisual::Name() { return particles_ ? particles_->name() : shared_str(); }
void R5RenderVisual::SetHudMode(BOOL hud)
{
    if (particles_)
        particles_->set_hud(hud != FALSE);
}
BOOL R5RenderVisual::GetHudMode() { return particles_ && particles_->hud(); }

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
    particles_.reset();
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
