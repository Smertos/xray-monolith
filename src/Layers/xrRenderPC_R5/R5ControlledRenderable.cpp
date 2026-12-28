#ifdef XR_MODULES
#include <math.h>
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine4;
import xr.r54;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "R5ControlledRenderable.h"

#include "R5RenderInterface.h"
#include "R5RenderVisual.h"
#endif

#include <algorithm>
#include <cmath>

namespace
{
bool is_finite_vector(const Fvector& value) noexcept
{
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool is_finite_matrix(const Fmatrix& value) noexcept
{
    for (u32 row = 0; row != 4; ++row)
    {
        for (u32 column = 0; column != 4; ++column)
        {
            if (!std::isfinite(value.m[row][column]))
                return false;
        }
    }
    return true;
}
} // namespace

R5ControlledRenderable::R5ControlledRenderable(R5RenderInterface& owner, ISpatial_DB& space,
    R5RenderVisual& visual, const Fmatrix& transform, std::size_t ordinal) noexcept
    : ISpatial(&space), owner_(owner), ordinal_(ordinal)
{
    renderable.pROS_Allowed = FALSE;
    renderable.xform = transform;
    renderable.visual = &visual;

    const vis_data& visibility = visual.getVisData();
    Fvector center;
    renderable.xform.transform_tiny(center, visibility.sphere.P);
    const float scale = std::max({ renderable.xform.i.magnitude(), renderable.xform.j.magnitude(),
        renderable.xform.k.magnitude() });
    const float radius = visibility.sphere.R * scale;

    valid_ = is_finite_matrix(renderable.xform) && is_finite_vector(center) &&
        is_finite_vector(visibility.sphere.P) && std::isfinite(visibility.sphere.R) &&
        visibility.sphere.R > 0.f && std::isfinite(scale) && scale > 0.f &&
        std::isfinite(radius) && radius > 0.f;
    if (!valid_)
    {
        renderable.visual = nullptr;
        return;
    }

    spatial.sphere.P = center;
    spatial.sphere.R = radius;
    spatial.type = STYPE_RENDERABLE;
}

R5ControlledRenderable::~R5ControlledRenderable()
{
    spatial_unregister();
    renderable.visual = nullptr;
}

bool R5ControlledRenderable::valid() const noexcept { return valid_; }
std::size_t R5ControlledRenderable::ordinal() const noexcept { return ordinal_; }
R5RenderVisual* R5ControlledRenderable::visual() const noexcept
{
    return static_cast<R5RenderVisual*>(renderable.visual);
}

bool R5ControlledRenderable::replace_visual(R5RenderVisual& visual) noexcept
{
    if (!valid_ || !renderable.visual || &visual.owner() != &owner_ ||
        !visual.belongs_to(owner_, owner_.geometry_owner_token()))
    {
        return false;
    }

    const vis_data& visibility = visual.getVisData();
    Fvector center;
    renderable.xform.transform_tiny(center, visibility.sphere.P);
    const float scale = std::max({ renderable.xform.i.magnitude(), renderable.xform.j.magnitude(),
        renderable.xform.k.magnitude() });
    const float radius = visibility.sphere.R * scale;
    if (!is_finite_vector(center) || !is_finite_vector(visibility.sphere.P) ||
        !std::isfinite(visibility.sphere.R) || visibility.sphere.R <= 0.f ||
        !std::isfinite(scale) || scale <= 0.f || !std::isfinite(radius) || radius <= 0.f)
    {
        return false;
    }

    const bool registered = spatial.node_ptr != nullptr;
    if (registered)
    {
        const Fsphere previous_sphere = spatial.sphere;
        spatial.sphere.P = center;
        spatial.sphere.R = radius;
        const bool stays_inside_registered_node = spatial_inside() != FALSE;
        spatial.sphere = previous_sphere;
        if (!stays_inside_registered_node)
            return false;
    }

    // The bounded replacement is published without unregistering. For a registered
    // producer we admit only a sphere already contained by its current node, so failure
    // cannot strand or re-register the previous producer state.
    renderable.visual = &visual;
    spatial.sphere.P = center;
    spatial.sphere.R = radius;
    return true;
}

IRenderable* R5ControlledRenderable::dcast_Renderable() { return this; }

void R5ControlledRenderable::renderable_Render()
{
    if (!valid_ || !renderable.visual || Render != &owner_)
    {
        owner_.fail_world_collection();
        return;
    }

    Render->set_Transform(&renderable.xform);
    Render->add_Visual(renderable.visual);
}
