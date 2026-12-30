#pragma once

#include "R5GameplayScene.h"
#include "R5LightWorld.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint32_t R5SpotShadowAtlasExtent = 2048;
inline constexpr std::uint32_t R5SpotShadowOptimalSize = 768;
inline constexpr std::uint32_t R5SpotShadowInitialSize = 1536;

struct SpotShadowSizeSettings
{
    float quality = 1.f;
    std::uint32_t minimum = 256;
    std::uint32_t maximum = 1536;
    // Part of the size by which a map may miss its size and keep the old one.
    float tolerance = .01f;
};

std::uint32_t r4_spot_shadow_size(const FrameLight& light,
    const float camera_position[3], const SpotShadowSizeSettings& settings,
    std::uint32_t cached_size = R5SpotShadowInitialSize) noexcept;

struct SpotShadowTileRequest
{
    std::uint64_t light_identity = 0;
    std::uint32_t size = 0;
};

struct SpotShadowTile
{
    std::uint64_t light_identity = 0;
    std::uint32_t page = 0;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t size = 0;
    // The size of the request, which is larger if the pages were full.
    std::uint32_t requested_size = 0;

    bool operator==(const SpotShadowTile&) const = default;
};

bool pack_r4_spot_shadow_tiles(
    std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles,
    std::uint32_t& page_count) noexcept;

// R4 fills as many pages as the lights need, one after the other. R5 samples
// all shadow maps in one pass, so its pages must exist together. Shrinks all
// tiles by the same factor until they fit into the pages. On entry, tiles holds
// those of the previous frame, which keep their place if the others then fit,
// unless all maps could become much larger.
inline constexpr std::uint32_t R5SpotShadowPageCount = 2;
inline constexpr std::uint32_t R5SpotShadowSmallestSize = 128;
bool fit_r5_spot_shadow_tiles(std::span<const SpotShadowTileRequest> requests,
    std::vector<SpotShadowTile>& tiles) noexcept;

// R4 light::export_ splits a shadowed point light into six views of 90 degrees,
// in the order +X, -X, +Y, -Y, +Z, -Z. Their identities are identity * 8 + 1
// to + 6, so that identity * 8 stays free for a spot light.
std::array<FrameLight, 6> r4_point_shadow_faces(const FrameLight& light) noexcept;

// How a spot light or a face looks at the world: compute_xf_spot of R4.
struct R5SpotProjection
{
    // Row-major, for mul(matrix, float4(world_position, 1)); y points up.
    std::array<float, 16> view_projection = {};
    std::array<float, 3> axis = {};
    // Width of the view at a distance of one metre.
    float width_per_metre = 0.f;
    float far_distance = 0.f;
};
R5SpotProjection r4_spot_projection(const FrameLight& light) noexcept;

// Whether the view can see a part of the sphere. A negative radius is unknown
// and counts as visible. Mirrors the test of cs_cull_local.
bool r5_sphere_visible(const R5SpotProjection& projection,
    const std::array<float, 4>& sphere) noexcept;

// A hash that stays the same while an object and its bones stay where they are.
std::uint64_t r5_caster_pose(std::span<const float, 16> world,
    std::span<const R5GpuSkinMatrix> bones) noexcept;

// How often a lamp draws its shadows again when only trees move in them: the values of
// r5_swaying_lamp_shadows.
enum class R5SwayingShadows : int
{
    EveryFrame,
    EverySecondFrame,
    // Trees sway slowly, once in six seconds. A leaf four metres above the ground may move
    // five centimetres, but never more often than every second frame.
    WhenTheyMoved,
};
// The part of the time between two such drawings that a frame of this length takes up.
float r5_sway_turn(R5SwayingShadows rate, float amplitude, float seconds) noexcept;

// Decides which shadow maps can stay as an earlier frame drew them. The GPU draws the
// others when they can darken something that the camera sees.
class R5ShadowMapCache
{
public:
    // Frames until a map is drawn again without a reason. It limits the life of
    // errors that the cache cannot see, such as a texture that arrived late.
    static constexpr std::uint32_t MaximumAge = 64;
    // What moves in the view of a map.
    enum class Motion
    {
        None,
        Trees,
        Objects,
    };

    // Call begin_frame, then the others once for each light or map of the frame.
    // The number of gameplay frames that the device has drawn tells whether the
    // last frame reached its maps. If not, all maps are drawn again. The second value
    // is that of r5_sway_turn. Maps in which only trees move take turns.
    void begin_frame(std::uint64_t drawn_frames, float sway_turn = 1.f) noexcept;
    // The range for the shadow maps of a light. Campfires change their range at
    // random in each frame, which must not change the projection.
    float stable_range(std::uint64_t light_identity, float range);
    // Whether this motion lets the map be drawn again in each frame. Then it is enough to
    // draw the part that the picture reads.
    bool redraws_each_frame(Motion motion) const noexcept
    {
        return motion == Motion::Objects || (motion == Motion::Trees && sway_turn_ >= 1.f);
    }
    // Returns why the map must be drawn again, or null if it can stay.
    const char* redraw(const SpotShadowTile& tile, const R5SpotProjection& projection,
        Motion motion);
    // Of a light that redraw() has seen in this frame. It stays while the map stays.
    std::uint32_t state_index(std::uint64_t light_identity) const;
    void clear() noexcept;

private:
    struct Entry
    {
        SpotShadowTile tile;
        std::array<float, 16> view_projection = {};
        bool moving = false;
        std::uint32_t age = 0;
        std::uint32_t state_index = 0;
    };
    // Another map can use the tile of a light that skips a frame, so only the
    // entries of the previous frame are valid.
    std::unordered_map<std::uint64_t, Entry> previous_;
    std::unordered_map<std::uint64_t, Entry> current_;
    std::unordered_map<std::uint64_t, float> previous_ranges_;
    std::unordered_map<std::uint64_t, float> current_ranges_;
    std::uint64_t drawn_frames_ = 0;
    // Grows by one while each map with trees gets its turn.
    double sway_phase_ = 0.;
    float sway_turn_ = 1.f;
    double last_sway_phase_ = 0.;
    std::bitset<R5ShadowViewStates> used_states_;
};

// Bits of R5GpuLocalShadowRecord::redraw.
inline constexpr std::uint32_t R5ShadowDraw = 1;
inline constexpr std::uint32_t R5ShadowDrawInPart = 2;

// The GPU view of a spot light. A light without a shadow map has no tile.
R5GpuLocalShadowRecord r5_local_shadow_record(
    const R5SpotProjection& projection, const SpotShadowTile* tile,
    std::uint32_t redraw, std::uint32_t state_index) noexcept;
} // namespace xray::render::r5
