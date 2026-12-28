#pragma once

#include "R5LightAdapters.h"

#ifndef XR_MODULES
#include "../../Include/R_light.h"
#include "../../xrEngine/Render.h"
#endif

#include <array>
#include <optional>

// A static lamp of build.lights. It lights only moving objects, through
// CROS_impl; the lightmaps contain its light for the level. The members are the
// ones that LightTrack.cpp reads from an R4 "light".
class R5HemiLight final : public R5Light
{
public:
    explicit R5HemiLight(const R_Light& source);

    Fvector position;
    Fvector direction;
    Fcolor color;
    float range = 0.f;
    float attenuation0 = 0.f;
    float attenuation1 = 0.f;
    float attenuation2 = 0.f;
    float falloff = 0.f;
    struct
    {
        bool bStatic = true;
    } flags;
};

// The light that reaches an object, in the layout of the instance record: the
// sky through the faces +x, +y, +z and L_material.x, then the sky through the
// faces -x, -y, -z and L_material.y.
struct R5ObjectLight
{
    std::array<float, 4> positive_and_hemi = {1.f, 1.f, 1.f, .75f};
    std::array<float, 4> negative_and_sun = {1.f, 1.f, 1.f, .75f};
};

// R4's CROS_impl, from the unchanged ../xrRender/LightTrack.cpp.
IRender_ObjectSpecific* r5_create_object_specific();
void r5_set_object_sun_direction(const Fvector& direction);
// Traces some rays for an object, at most once per frame.
void r5_trace_object_light(IRenderable& object);
// apply_object of R4: smooths the light, and traces when the object moved or the
// last trace is old. Without permission to trace, an object that was never
// traced has no light yet. traced tells whether rays were cast.
std::optional<R5ObjectLight> r5_object_light(
    IRenderable& object, bool may_trace, bool& traced);
