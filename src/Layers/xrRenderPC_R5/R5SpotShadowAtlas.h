#pragma once

#include "R5GameplayScene.h"
#include "R5LightWorld.h"

#include <array>
#include <bitset>
#include <cstdint>
#include <limits>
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
    // Where the pixels are that choose this view. A face of a point light is wider.
    float pixel_width_per_metre = 0.f;
    float far_distance = 0.f;
    // The lights read only this part of the width and the height, around the middle. What
    // lies beside it is not cleared and gets no casters.
    float read_share = 1.f;
    // The lamp lights nothing farther away, and what lies there casts no shadow for it. In
    // the corners, the view reaches farther.
    float range = 0.f;
};
R5SpotProjection r4_spot_projection(const FrameLight& light) noexcept;
// For a map of this many texels.
float r5_read_share(const R5SpotProjection& projection, std::uint32_t size) noexcept;
float r5_caster_range(const R5SpotProjection& projection, std::uint32_t size) noexcept;

// Whether the view can see a part of the sphere. A negative radius is unknown
// and counts as visible. Mirrors the test of cs_cull_local.
bool r5_sphere_visible(const R5SpotProjection& projection,
    const std::array<float, 4>& sphere) noexcept;

// One shadow map of a lamp, as something that casts a shadow into it.
struct R5CasterView
{
    R5SpotProjection projection;
    std::array<float, 3> light = {};
    std::uint32_t size = 0;
};

struct R5MovingCaster
{
    std::array<float, 4> sphere = {};
    // Its place in the world queue. An object that has gone has none.
    std::size_t draw = std::numeric_limits<std::size_t>::max();
    // How far a point of it may have moved, in metres. Below 0 for an object that came or
    // went.
    float distance = -1.f;
};

// Finds the objects that moved in the shadow maps. An object at rest is not the same in
// each frame: as long as the physics keep it awake, its place is rounded in another way in
// each frame, and it can tremble by less than a map can show. So each object is compared
// with the pose in which it last counted as moved, which also finds slow movements.
class R5CasterMotion
{
public:
    // The part of a texel by which a shadow may be out of place. The filter of the
    // shadows is some texels wide.
    static constexpr float Tolerance = .1f;

    // Call begin_frame, then add for each draw of an object, then finish.
    void begin_frame(std::span<const R5CasterView> views);
    // "key" tells the draws of an object from those of all others. No vertex is farther
    // than "reach" from the origin of the mesh, before the bones move it.
    void add(std::uint64_t key, const std::array<float, 4>& sphere,
        std::span<const float, 16> world, std::span<const R5GpuSkinMatrix> bones, float reach,
        std::size_t draw);
    // Where something moved, came or went. An object that moved is there twice.
    std::span<const R5MovingCaster> finish();
    void clear() noexcept;

private:
    struct Entry
    {
        std::array<float, 4> sphere = {};
        std::array<float, 16> world = {};
        std::vector<R5GpuSkinMatrix> bones;
        std::uint64_t frame = 0;
    };
    float tolerance(const std::array<float, 4>& sphere) const noexcept;

    std::vector<R5CasterView> views_;
    std::unordered_map<std::uint64_t, Entry> entries_;
    std::vector<R5MovingCaster> moving_;
    std::uint64_t frame_ = 0;
};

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
    // Frames until a map is drawn again without a reason, with the shadows of the level. It
    // limits the life of errors that the cache cannot see, such as a texture that arrived
    // late.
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
    // The range for the shadow maps of a light. A light can change its range often, as a
    // campfire does while it goes out, which must not change the projection each time.
    float stable_range(std::uint64_t light_identity, float range);
    // Returns why the map must be drawn again, or null if it can stay.
    const char* redraw(const SpotShadowTile& tile, const R5SpotProjection& projection,
        Motion motion);
    // Why the map must be drawn again with the shadows of the level, or null if only what
    // can move is drawn on top of them. redraw() then agrees.
    const char* level_outdated(const SpotShadowTile& tile,
        const R5SpotProjection& projection) const;
    // Of a light that redraw() has seen in this frame. It stays while the map stays.
    std::uint32_t state_index(std::uint64_t light_identity) const;
    void clear() noexcept;

private:
    struct Entry
    {
        SpotShadowTile tile;
        std::array<float, 16> view_projection = {};
        bool moving = false;
        // Frames since the level was drawn.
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
    double last_sway_phase_ = 0.;
    std::bitset<R5ShadowViewStates> used_states_;
};

// The GPU view of a spot light. A light without a shadow map has no tile. "redraw" is 0,
// R5ShadowRedraw, or R5ShadowRedrawAll.
R5GpuLocalShadowRecord r5_local_shadow_record(
    const R5SpotProjection& projection, const SpotShadowTile* tile,
    std::uint32_t redraw, std::uint32_t state_index) noexcept;
} // namespace xray::render::r5
