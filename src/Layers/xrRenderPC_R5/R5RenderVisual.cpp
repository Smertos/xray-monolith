#include "../../xrEngine/stdafx.h"
#include "R5RenderVisual.h"

#include "../../xrEngine/Fmesh.h"
#include "R5RenderInterface.h"

#include <utility>

namespace xray::render::r5
{
SampledOpaqueMaterialRecord::SampledOpaqueMaterialRecord(GeometryOwnerToken owner,
    SampledOpaqueMaterialHandle handle, TextureHandle texture, WorldPipelineHandle pipeline,
    const SampledImageInfo& image) noexcept
    : owner_(owner), handle_(handle), texture_(texture), pipeline_(pipeline), image_(image)
{
}

GeometryOwnerToken SampledOpaqueMaterialRecord::owner() const noexcept { return owner_; }
SampledOpaqueMaterialHandle SampledOpaqueMaterialRecord::handle() const noexcept { return handle_; }
TextureHandle SampledOpaqueMaterialRecord::texture() const noexcept { return texture_; }
WorldPipelineHandle SampledOpaqueMaterialRecord::pipeline() const noexcept { return pipeline_; }
const SampledImageInfo& SampledOpaqueMaterialRecord::image() const noexcept { return image_; }

GeometryRecord::GeometryRecord(GeometryOwnerToken owner, MeshHandle mesh, WorldPipelineHandle pipeline,
    const GeometrySlice& slice, const GeometryBounds& bounds) noexcept
    : owner_(owner), mesh_(mesh), pipeline_(pipeline), draw_kind_(WorldDrawKind::PositionColor),
      slice_(slice), bounds_(bounds)
{
}

GeometryRecord::GeometryRecord(GeometryOwnerToken owner, MeshHandle mesh,
    std::shared_ptr<const SampledOpaqueMaterialRecord> material,
    const GeometrySlice& slice, const GeometryBounds& bounds) noexcept
    : owner_(owner), mesh_(mesh), pipeline_(material ? material->pipeline() : WorldPipelineHandle{}),
      draw_kind_(WorldDrawKind::SampledOpaque), material_(std::move(material)), slice_(slice), bounds_(bounds)
{
}

GeometryOwnerToken GeometryRecord::owner() const noexcept { return owner_; }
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
    : owner_(&owner), owner_token_(owner_token), geometry_(std::move(geometry))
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

R5RenderVisual::~R5RenderVisual() = default;

vis_data& R5RenderVisual::getVisData() { return visibility_; }
u32 R5RenderVisual::getType() { return MT_NORMAL; }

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

bool R5RenderVisual::belongs_to(const R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token) const noexcept
{
    return owner_ == &owner && owner_token_ == owner_token &&
        xray::render::r5::valid_owner_token(owner_token_) && geometry_ &&
        geometry_->owner() == owner_token_;
}

bool R5RenderVisual::release_geometry(const R5RenderInterface& owner,
    xray::render::r5::GeometryOwnerToken owner_token) noexcept
{
    if (!belongs_to(owner, owner_token))
        return false;

    geometry_.reset();
    visibility_.clear();
    return true;
}

void R5RenderVisual::detach_owner() noexcept
{
    owner_ = nullptr;
    owner_token_ = {};
}
