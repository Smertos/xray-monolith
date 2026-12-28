#ifdef XR_MODULES
#include <math.h>
#include "xrPrelude.h"
import std.compat;
import xr.r5.pure;
#endif
#ifndef XR_MODULES
#include "R5FrameEnvironment.h"
#endif

#include <algorithm>
#include <cmath>

namespace xray::render::r5
{
namespace
{
bool finite_values(const float* values, std::size_t count) noexcept
{
    return std::all_of(values, values + count,
        [](float value) { return std::isfinite(value); });
}
}

bool valid_frame_environment(const FrameEnvironment& environment) noexcept
{
    return finite_values(environment.sun_direction, 3) &&
        finite_values(environment.sun_color, 3) &&
        finite_values(environment.ambient, 3) &&
        finite_values(environment.hemi_color, 4) &&
        finite_values(environment.fog_color, 3) &&
        finite_values(environment.sky_color, 3) &&
        finite_values(environment.clouds_color, 4) &&
        finite_values(environment.rain_color, 3) &&
        std::isfinite(environment.water_intensity) &&
        std::isfinite(environment.sun_shafts_intensity) &&
        std::isfinite(environment.rain_density) &&
        environment.rain_density >= 0.f && environment.rain_density <= 1.f &&
        std::isfinite(environment.fog_density) &&
        environment.fog_density >= 0.f &&
        std::isfinite(environment.fog_near) &&
        std::isfinite(environment.fog_far) &&
        environment.fog_far >= environment.fog_near &&
        std::isfinite(environment.fog_distance) &&
        environment.fog_distance >= 0.f &&
        std::isfinite(environment.far_plane) &&
        environment.far_plane > 0.f &&
        std::isfinite(environment.sky_rotation) &&
        std::isfinite(environment.wind_velocity) &&
        std::isfinite(environment.wind_direction) &&
        std::isfinite(environment.volumetric_intensity_factor) &&
        std::isfinite(environment.volumetric_distance_factor) &&
        std::isfinite(environment.environment_weight) &&
        environment.environment_weight >= 0.f &&
        environment.environment_weight <= 1.f;
}
} // namespace xray::render::r5
