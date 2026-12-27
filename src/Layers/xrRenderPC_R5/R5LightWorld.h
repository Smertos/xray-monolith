#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace xray::render::r5
{
enum class FrameLightType : std::uint8_t
{
    Direct,
    Point,
    Spot,
    OmniPart,
    Reflected,
};

struct FrameLight
{
    std::uint64_t identity = 0;
    FrameLightType type = FrameLightType::Point;
    bool shadow = false;
    bool volumetric = false;
    bool indirect = false;
    bool hud = false;
    bool player_light = false;
    float position[3] = {};
    float direction[3] = {0.f, -1.f, 0.f};
    float right[3] = {};
    float color[4] = {1.f, 1.f, 1.f, 1.f};
    float range = 8.f;
    float cone = 1.0471975512f;
    float virtual_size = 0.1f;
    float volumetric_quality = 1.f;
    float volumetric_intensity = 1.f;
    float volumetric_distance = 1.f;
    std::string texture;
};

bool valid_frame_light(const FrameLight& light) noexcept;
float frame_light_influence_distance_squared(
    const FrameLight& light, const float camera_position[3]) noexcept;

// spatial.sphere of R4 light::spatial_move, as x, y, z and radius.
std::array<float, 4> r4_light_sphere(const FrameLight& light) noexcept;

// R4 light::get_LOD: shadowed lights fade out with distance, others never do.
// The ssa values are r_ssaGLOD_start and r_ssaGLOD_end.
float r4_light_fade(const FrameLight& light, const float camera_position[3],
    float slight_fade, float ssa_start, float ssa_end) noexcept;

class FrameLightSet
{
public:
    bool replace(std::vector<FrameLight> lights) noexcept;
    bool replace_reusing(std::vector<FrameLight>& lights) noexcept;
    void clear() noexcept;

    const std::vector<FrameLight>& lights() const noexcept { return lights_; }
    std::size_t shadowed_count() const noexcept { return shadowed_count_; }
    std::size_t volumetric_count() const noexcept { return volumetric_count_; }
    std::size_t hud_count() const noexcept { return hud_count_; }
    std::size_t player_light_count() const noexcept { return player_light_count_; }

private:
    std::vector<FrameLight> lights_;
    std::size_t shadowed_count_ = 0;
    std::size_t volumetric_count_ = 0;
    std::size_t hud_count_ = 0;
    std::size_t player_light_count_ = 0;
};
} // namespace xray::render::r5
