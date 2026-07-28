#include "../../xrEngine/stdafx.h"
#include "R5LightAdapters.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace
{
constexpr float R5MaximumSpotCone = 2.1118483949f;

std::uint64_t allocate_light_identity() noexcept
{
    static std::atomic<std::uint64_t> next_identity{1};
    std::uint64_t identity =
        next_identity.fetch_add(1, std::memory_order_relaxed);
    if (identity == 0)
        identity = next_identity.fetch_add(1, std::memory_order_relaxed);
    return identity;
}

Fvector load_vector(const float (&source)[3])
{
    Fvector result;
    result.set(source[0], source[1], source[2]);
    return result;
}

void store_vector(const Fvector& source, float (&destination)[3])
{
    destination[0] = source.x;
    destination[1] = source.y;
    destination[2] = source.z;
}
}

R5Light::R5Light() : ISpatial(g_SpatialSpace)
{
    light_.identity = allocate_light_identity();
    spatial.type = STYPE_LIGHTSOURCE;
    update_spatial_bounds();
}

R5Light::~R5Light()
{
    set_active(false);
}

void R5Light::set_type(LT type)
{
    const auto converted =
        static_cast<xray::render::r5::FrameLightType>(type);
    if (light_.type == converted)
        return;
    light_.type = converted;
    mark_changed();
    update_spatial_bounds();
}

void R5Light::set_active(bool active)
{
    if (active == active_)
        return;
    active_ = active;
    if (active_)
    {
        spatial_register();
        update_spatial_bounds();
    }
    else
    {
        spatial_unregister();
    }
}

void R5Light::set_shadow(bool shadow)
{
    if (light_.shadow == shadow)
        return;
    light_.shadow = shadow;
    mark_changed();
}

void R5Light::set_indirect(bool indirect)
{
    if (light_.indirect == indirect)
        return;
    light_.indirect = indirect;
    mark_changed();
}

void R5Light::set_volumetric_quality(float quality)
{
    light_.volumetric_quality = std::max(quality, 0.f);
}

void R5Light::set_volumetric_intensity(float intensity)
{
    light_.volumetric_intensity = std::max(intensity, 0.f);
}

void R5Light::set_volumetric_distance(float distance)
{
    light_.volumetric_distance = std::max(distance, 0.f);
}

void R5Light::set_position(const Fvector& position, float eps)
{
    const Fvector previous = load_vector(light_.position);
    if (previous.similar(position, eps))
        return;
    store_vector(position, light_.position);
    mark_changed();
    update_spatial_bounds();
}

void R5Light::set_rotation(
    const Fvector& direction, const Fvector& right, float eps)
{
    Fvector normalized_direction;
    Fvector normalized_right;
    normalized_direction.normalize_safe(direction);
    normalized_right.normalize_safe(right);
    const Fvector previous = load_vector(light_.direction);
    const Fvector previous_right = load_vector(light_.right);
    store_vector(normalized_direction, light_.direction);
    store_vector(normalized_right, light_.right);
    if (!previous.similar(normalized_direction, eps) ||
        !previous_right.similar(normalized_right, eps))
    {
        mark_changed();
        update_spatial_bounds();
    }
}

void R5Light::set_cone(float cone)
{
    R_ASSERT2(cone >= 0.f && cone < R5MaximumSpotCone,
        "R5 light cone exceeds R4's 120-degree contract");
    const float converted = std::clamp(cone, 0.f,
        std::nextafter(R5MaximumSpotCone, 0.f));
    if (light_.cone == converted)
        return;
    light_.cone = converted;
    mark_changed();
    update_spatial_bounds();
}

void R5Light::set_range(float range)
{
    const float converted = std::max(range, 0.f);
    if (light_.range == converted)
        return;
    light_.range = converted;
    mark_changed();
    update_spatial_bounds();
}

void R5Light::set_virtual_size(float size)
{
    light_.virtual_size = std::max(size, 0.f);
}

void R5Light::set_texture(LPCSTR texture)
{
    light_.texture = texture ? texture : "";
}

void R5Light::set_color(const Fcolor& color)
{
    if (light_.color[0] == color.r && light_.color[1] == color.g &&
        light_.color[2] == color.b && light_.color[3] == color.a)
        return;
    light_.color[0] = color.r;
    light_.color[1] = color.g;
    light_.color[2] = color.b;
    light_.color[3] = color.a;
    mark_changed();
}

void R5Light::set_color(float red, float green, float blue)
{
    if (light_.color[0] == red && light_.color[1] == green &&
        light_.color[2] == blue && light_.color[3] == 1.f)
        return;
    light_.color[0] = red;
    light_.color[1] = green;
    light_.color[2] = blue;
    light_.color[3] = 1.f;
    mark_changed();
}

Fvector R5Light::spatial_sector_point()
{
    return load_vector(light_.position);
}

void R5Light::update_spatial_bounds()
{
    const Fvector position = load_vector(light_.position);
    const Fvector direction = load_vector(light_.direction);
    switch (light_.type)
    {
    case xray::render::r5::FrameLightType::Spot:
        if (light_.cone >= PI_DIV_2)
        {
            spatial.sphere.P.mad(position, direction, light_.range);
            spatial.sphere.R =
                light_.range * std::tan(light_.cone * 0.5f);
        }
        else
        {
            spatial.sphere.R = light_.range /
                (2.f * _sqr(std::cos(light_.cone * 0.5f)));
            spatial.sphere.P.mad(
                position, direction, spatial.sphere.R);
        }
        break;
    case xray::render::r5::FrameLightType::OmniPart:
        spatial.sphere.R = light_.range * 0.7071067811865475f;
        spatial.sphere.P.mad(
            position, direction, spatial.sphere.R);
        break;
    default:
        spatial.sphere.set(position, light_.range);
        break;
    }
    ISpatial::spatial_move();
}

void R5Glow::set_position(const Fvector& position, float eps)
{
    if (!position_.similar(position, eps))
        position_ = position;
}

void R5Glow::set_direction(const Fvector& direction)
{
    direction_.normalize_safe(direction);
}
