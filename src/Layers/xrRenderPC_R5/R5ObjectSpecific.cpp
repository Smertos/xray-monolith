#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.cdb4;
import xr.core;
import xr.engine13;
import xr.engine5;
import xr.r5;
import xr.r53;
#endif
#ifndef XR_MODULES
#include "../../xrEngine/stdafx.h"
#include "../../xrEngine/IGame_Level.h"
#include "../../xrEngine/IRenderable.h"
#include "../xrRender/xrRender_console.h"
#include "R5ObjectSpecific.h"
#endif

// What LightTrack.cpp expects from its renderer.
#define R_R1 1
#define R_R4 4
#define RENDER R_R4
// The engine declares a class of this name.
#define light R5HemiLight

namespace
{
struct
{
    xr_vector<ISpatial*> lstSpatial;
    struct
    {
        struct
        {
            std::optional<R5HemiLight> value;
            R5HemiLight* _get() { return &*value; }
        } sun_adapted;
    } Lights;
} RImplementation;
}

#include "../xrRender/LightTrack.cpp"
#undef light

R5HemiLight::R5HemiLight(const R_Light& source)
    : position(source.position), direction(source.direction), range(source.range),
      attenuation0(source.attenuation0), attenuation1(source.attenuation1),
      attenuation2(source.attenuation2), falloff(source.falloff)
{
    color.set(source.diffuse.x, source.diffuse.y, source.diffuse.z, 1.f);
    set_type(IRender_Light::POINT);
    set_position(position);
    set_range(range);
    spatial.type = STYPE_LIGHTSOURCEHEMI;
}

namespace
{
CROS_impl* object_specific(IRenderable& object)
{
    return static_cast<CROS_impl*>(object.renderable_ROS());
}
}

IRender_ObjectSpecific* r5_create_object_specific()
{
    return xr_new<CROS_impl>();
}

void r5_set_object_sun_direction(const Fvector& direction)
{
    auto& sun = RImplementation.Lights.sun_adapted.value;
    if (!sun)
        sun.emplace(R_Light());
    sun->direction = direction;
}

void r5_trace_object_light(IRenderable& object)
{
    if (CROS_impl* specific = object_specific(object))
        specific->update(&object);
}

std::optional<R5ObjectLight> r5_object_light(
    IRenderable& object, bool may_trace, bool& traced)
{
    traced = false;
    CROS_impl* specific = object_specific(object);
    if (!specific)
        return std::nullopt;
    const u32 last_trace = specific->dwFrame;
    // Without an object this only smooths.
    specific->update_smooth(may_trace ? &object : nullptr);
    traced = specific->dwFrame != last_trace;
    if (specific->result_count == 0)
        return std::nullopt;
    const float* cube = specific->get_hemi_cube();
    return R5ObjectLight{
        {cube[CROS_impl::CUBE_FACE_POS_X], cube[CROS_impl::CUBE_FACE_POS_Y],
            cube[CROS_impl::CUBE_FACE_POS_Z], .75f * specific->get_hemi()},
        {cube[CROS_impl::CUBE_FACE_NEG_X], cube[CROS_impl::CUBE_FACE_NEG_Y],
            cube[CROS_impl::CUBE_FACE_NEG_Z], .75f * specific->get_sun()}};
}
