#pragma once

#include "R5DrawPacket.h"
#include "R5RainMaps.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace xray::render::r5
{
inline constexpr std::uint32_t R5GameplayInvalidIndex = 0xffffffffU;
inline constexpr std::uint32_t R5GameplayMaxDraws = 65'536U;
// Of one draw that brings its own geometry, because all indices have 16 bits.
inline constexpr std::uint32_t R5GameplayMaxDynamicVertices = 65'536U;
inline constexpr std::uint32_t R5GameplayMaxLights = 256U;
inline constexpr std::uint32_t R5GameplayMaxLocalShadows = 64U;
// The maps of two frames, because a new map must not take the state of one that is
// about to go.
inline constexpr std::uint32_t R5ShadowViewStates = 2U * R5GameplayMaxLocalShadows;
// A light has one view, or six if it is a point light with a shadow map.
inline constexpr std::uint32_t R5GameplayMaxLightViews =
    R5GameplayMaxLights + 5U * R5GameplayMaxLocalShadows;
inline constexpr std::uint32_t R5GameplayDrawDomainMask = 3U;
inline constexpr std::uint32_t R5GameplayDrawDynamicGeometry = 4U;
inline constexpr std::uint32_t R5GameplayDrawTreeStatic = 8U;
// The camera, or the shadow maps, skip the draw.
inline constexpr std::uint32_t R5GameplayDrawShadowOnly = 1U << 4U;
// Not for shadows. Together with ShadowOnly: for the shadows of lamps, but not for the sun.
inline constexpr std::uint32_t R5GameplayDrawCameraOnly = 1U << 5U;
// Of a draw in the G-buffer: the second half of its triangles is the first one turned
// around; see R5TriangleCopies.h. The ordered streams use bits 6 to 15 for the following.
inline constexpr std::uint32_t R5GameplayDrawCopies = 1U << 6U;
// Of a cutout in the G-buffer: the camera also sees the back of its triangles. The upper byte
// of the tangent is the sky light there. Everything else shows only its front.
inline constexpr std::uint32_t R5GameplayDrawTwoSided = 1U << 7U;
inline constexpr std::uint32_t R5GameplayDrawBlendShift = 6U;
// Four bits: R5WaterKind or R5TransparentKind, by stream.
inline constexpr std::uint32_t R5GameplayDrawKindShift = 9U;
// Two bits: R5Reflection or R5Fade, by kind.
inline constexpr std::uint32_t R5GameplayDrawVariantShift = 13U;
// R4 "strict sorting". The shaders do not read it.
inline constexpr std::uint32_t R5GameplayDrawSorted = 1U << 15U;
// Within the range where R4 selects its HQ shaders, which add detail textures.
inline constexpr std::uint32_t R5GameplayDrawNear = 1U << 16U;
// Three bits: R5OrderedStream.
inline constexpr std::uint32_t R5GameplayDrawStreamShift = 17U;
// The instance holds the light that reaches an object; see R5InstanceRecord.
inline constexpr std::uint32_t R5GameplayDrawObjectLight = 1U << 20U;
// Geometry of the level, which does not move. Only this stops the rain, as in R4.
inline constexpr std::uint32_t R5GameplayDrawLevel = 1U << 21U;
// The material sampler that clamps instead of repeating its texture.
inline constexpr std::uint32_t R5GameplaySamplerClamp = 1U;
inline constexpr std::uint32_t R5GameplaySamplerPointClamp = 2U;
// Repeats its texture without anisotropy, like smp_linear of R4.
inline constexpr std::uint32_t R5GameplaySamplerLinear = 3U;
// Compares with a shadow map and filters the results of the four nearest texels.
inline constexpr std::uint32_t R5GameplaySamplerShadow = 4U;
// One for each kind of map, from here on; see r5_map_filter.
inline constexpr std::uint32_t R5GameplaySamplerMaps = 5U;
inline constexpr std::size_t R5GameplayMapKinds = 5;

// How a kind of map is filtered. The setting r5_map_filters has a digit for each kind.
struct R5MapFilter
{
    // At most this many probes; 0 for as many as r__tf_aniso allows.
    float anisotropy = 0.f;
    // Without r__tf_mipbias.
    bool neutral_bias = false;
    // Reads one mip level instead of a mix of two.
    bool nearest_mip = false;
    bool operator==(const R5MapFilter&) const = default;
};
using R5MapFilters = std::array<R5MapFilter, R5GameplayMapKinds>;

// The last digit is the first kind.
constexpr R5MapFilters r5_map_filters(int setting) noexcept
{
    constexpr std::array<R5MapFilter, 8> choices = {{{}, {4.f}, {2.f}, {1.f},
        {4.f, true}, {1.f, true}, {4.f, true, true}, {1.f, true, true}}};
    R5MapFilters result;
    for (R5MapFilter& filter : result)
    {
        filter = choices[static_cast<std::size_t>(setting % 10) % choices.size()];
        setting /= 10;
    }
    return result;
}

// The draws of an ordered stream keep their place in the scene. GPU culling,
// which compacts draws in any order, sees only draws without a stream. The
// scene keeps the streams in this order behind all other draws.
enum class R5OrderedStream : std::uint32_t
{
    None,
    Wallmarks,
    Water,
    Transparent,
    Distortion,
    Flares,
};

// Per-frame draw sources, in the order they keep their slots when a frame
// exceeds R5GameplayMaxDraws. World includes the HUD.
struct R5GameplayDrawCounts
{
    std::size_t world = 0;
    std::size_t lods = 0;
    std::size_t particles = 0;
    std::size_t details = 0;
    // World draws that only the shadow maps see.
    std::size_t casters = 0;

    constexpr std::size_t total() const noexcept
    {
        return world + lods + particles + details + casters;
    }
};

// The GPU culling outputs hold exactly R5GameplayMaxDraws records, so a larger
// scene would write past them.
constexpr R5GameplayDrawCounts clamp_r5_gameplay_draws(
    const R5GameplayDrawCounts& requested) noexcept
{
    std::size_t remaining = R5GameplayMaxDraws;
    const auto take = [&remaining](std::size_t count) {
        const std::size_t granted = count < remaining ? count : remaining;
        remaining -= granted;
        return granted;
    };
    R5GameplayDrawCounts granted;
    granted.world = take(requested.world);
    granted.lods = take(requested.lods);
    granted.particles = take(requested.particles);
    granted.details = take(requested.details);
    granted.casters = take(requested.casters);
    return granted;
}

enum class R5GameplayShaderFamily : std::uint32_t
{
    RigidOpaque,
    RigidAlphaTest,
    SkinnedOpaque,
    SkinnedAlphaTest,
    Tree,
    Terrain,
    Hud,
    Lod,
    Detail,
    Particle,
};

struct R5GameplayEnvironmentImages
{
    std::array<TextureHandle, 2> sky_textures = {};
    std::array<TextureHandle, 2> cloud_textures = {};
    // Low-resolution "#small" sky cubes that light the hemisphere.
    std::array<TextureHandle, 2> environment_textures = {};
    TextureHandle rain_texture = {};
    TextureHandle rain_splash = {};
    TextureHandle water_normal = {};
    TextureHandle water_distortion = {};
    TextureHandle water_foam = {};
    TextureHandle sun_disc = {};
    // By R5Reflection, without its first element.
    std::array<TextureHandle, 3> reflections = {};
    // Lookup tables of the antialiasing.
    TextureHandle smaa_area = {};
    TextureHandle smaa_search = {};
    TextureHandle noise = {};
    // Drops on wet surfaces: slices of a volume, and drops that slide down.
    TextureHandle water_splashes = {};
    TextureHandle water_flow = {};
    std::array<TextureHandle, 2> color_maps = {};
    // Cracks in the glass of the gas mask.
    TextureHandle visor_cracks = {};
};

// A texture that a graph node always reads from the same file.
struct R5FixedEnvironmentImage
{
    std::string_view source;
    std::string_view texture;
    TextureHandle R5GameplayEnvironmentImages::*member;
    // The depth of a volume texture, whose slices R5 loads as layers.
    std::uint32_t layers = 1;
};

// The renderer requests these with the level. Without one of them its effect
// stays off and nothing else fails, so a test compares the list with the graph.
inline constexpr std::array<R5FixedEnvironmentImage, 10> R5FixedEnvironmentImages = {{
    {"builtin.environment.rain", "fx\\fx_rain", &R5GameplayEnvironmentImages::rain_texture},
    // As dm\rain.dm says.
    {"builtin.environment.rainSplash", "fx\\fx_rainsplash1",
        &R5GameplayEnvironmentImages::rain_splash},
    {"builtin.environment.waterNormal", "water\\water_normal",
        &R5GameplayEnvironmentImages::water_normal},
    {"builtin.environment.waterDistortion", "water\\water_dudv",
        &R5GameplayEnvironmentImages::water_distortion},
    {"builtin.environment.waterFoam", "water\\water_foam",
        &R5GameplayEnvironmentImages::water_foam},
    {"builtin.environment.smaaArea", "shaders\\smaa\\area_tex_dx11",
        &R5GameplayEnvironmentImages::smaa_area},
    {"builtin.environment.smaaSearch", "shaders\\smaa\\search_tex",
        &R5GameplayEnvironmentImages::smaa_search},
    {"builtin.environment.noise", "fx\\fx_noise2", &R5GameplayEnvironmentImages::noise},
    {"builtin.environment.waterSplashes", "water\\water_sbumpvolume",
        &R5GameplayEnvironmentImages::water_splashes, 16},
    {"builtin.environment.waterFlow", "water\\water_flowing_nmap",
        &R5GameplayEnvironmentImages::water_flow},
}};

struct R5GpuFrameData
{
    std::array<float, 16> view_projection = {};
    // Clip-to-world matrices; see store_r5_gameplay_inverse_matrix.
    std::array<float, 16> inverse_view_projection = {};
    std::array<float, 16> previous_view_projection = {};
    // These four measure positions from camera_position.
    std::array<float, 16> hud_view_projection = {};
    std::array<float, 16> camera_hud_view_projection = {};
    std::array<float, 16> inverse_hud_view_projection = {};
    std::array<float, 16> inverse_camera_hud_view_projection = {};
    std::array<float, 4> camera_position = {};
    std::array<float, 4> resolution_and_inverse = {};
    std::array<float, 4> time_and_frame = {};
    std::array<float, 4> fog_parameters = {};
    std::array<float, 4> fog_color = {};
    std::array<float, 4> wind_direction_and_strength = {};
    std::array<float, 4> vegetation_wave = {};
    std::array<float, 4> environment_ambient = {};
    std::array<float, 4> environment_hemi = {};
    std::array<float, 4> sun_color = {};
    std::array<float, 4> sun_direction = {0, -1, 0, 0};
    std::array<float, 4> sky_color_and_weight = {};
    std::array<float, 4> sky_rotation_and_padding = {};
    std::array<float, 4> clouds_color = {};
    std::array<float, 4> rain_color_and_density = {};
    std::array<float, 4> weather_wind = {};
    std::array<float, 16> rain_view_projection = {};
    std::array<float, 16> inverse_rain_view_projection = {};
    // See store_r4_wet_surfaces.
    std::array<float, 4> wet_cells = {};
    std::array<float, 4> rain_direction_and_bias = {0, -1, 0, 0.001f};
    std::array<std::uint32_t, 4> rain_simulation = {};
    // See R5ExposureFeedback. These values lead to an exposure of 1.
    std::array<float, 4> display_parameters = {1, 0, 1, 1};
    std::array<std::uint32_t, 4> renderer_settings0 = {};
    // r2_smaa, bloom, distortion, and the number of
    // local_shadows to search for shadow maps.
    std::array<std::uint32_t, 4> renderer_settings1 = {};
    std::array<float, 4> forward_ambient_and_water = {};
    std::array<float, 4> forward_hemi = {};
    std::array<float, 4> forward_sun = {};
    std::array<float, 4> sun_disc = {};
    std::array<float, 4> sun_disc_color = {};
    // Neutral values; see store_r4_screen_effects.
    std::array<float, 4> effect_color = {1, 1, 1, 1};
    std::array<float, 4> effect_gray = {0, 0, 0, 1};
    std::array<float, 4> effect_add = {};
    std::array<float, 4> effect_shift = {};
    std::array<float, 4> effect_noise = {};
    // Neutral values; see store_r4_corrections.
    std::array<float, 4> image_corrections = {1, 1, 1, 0};
    std::array<float, 4> color_grading = {};
    std::array<float, 4> vignette = {};
    std::array<std::array<float, 4>, 2> film_curve = {};
    std::array<float, 4> film_gamma_and_bloom = {1, 0, 0, 0};
    std::array<std::array<float, 4>, 4> bloom_weights = {};
    std::array<float, 4> pda_screen = {0, 0, 1, 0};
    std::array<float, 4> sun_shafts = {};
    std::array<float, 16> wet_view_projection = {};
    std::array<float, 4> wet_surfaces = {};
    std::array<float, 4> visor = {};
    // See r4_depth_of_field.
    std::array<float, 4> depth_of_field = {};
    // See r5_distortion_area.
    std::array<float, 4> distortion_area = {};
};

// Passes whose effect a setting or the weather has switched off. Nothing reads their
// images then, so the renderer does not begin them.
constexpr bool r5_pass_is_off(std::string_view node, const R5GpuFrameData& frame) noexcept
{
    if (node == "gameplay_rain_occlusion" || node == "gameplay_rain_streaks" ||
        node == "gameplay_rain_splashes")
        return frame.rain_color_and_density[3] <= .0001f;
    if (node == "gameplay_wet_occlusion")
        return frame.wet_surfaces[0] <= 0.f;
    // Without casters of the sun its light is off; see sun_views.hlsl. Only the search for a
    // pixel that wants it goes on.
    if (frame.sun_direction[3] < 0.f && node.starts_with("gameplay_sun_"))
        return node != "gameplay_sun_views_begin" && node != "gameplay_sun_views";
    if (node == "gameplay_sun_shafts")
        return frame.sun_shafts[0] <= 0.f;
    if (node == "gameplay_dof_blur_x" || node == "gameplay_dof_blur_y" || node == "gameplay_dof")
        return frame.depth_of_field[1] <= 0.f;
    if (node == "gameplay_smaa_edges" || node == "gameplay_smaa_weights")
        return frame.renderer_settings1[0] == 0;
    // They also draw the gas mask.
    if (node == "gameplay_distortion_scene" || node == "gameplay_distortion_mask" ||
        node == "gameplay_distortion")
        return frame.renderer_settings1[2] == 0 && frame.visor[0] <= 0.f;
    return false;
}

// The distances of r2_dof and r2_dof_sky for the GPU, as DOFFactor of R4
// depth_of_field.ps uses them.
constexpr std::array<float, 4> r4_depth_of_field(
    float near_blur, float focus, float far_blur, float sky) noexcept
{
    if (!(far_blur > focus))
        return {};
    return {focus, 1.f / (far_blur - focus), near_blur < focus ? 1.f / (near_blur - focus) : 0.f,
        sky};
}

struct R5GpuSunShadowData
{
    std::array<std::array<float, 16>, 3> view_projection = {};
    std::array<float, 4> split_distances = {};
    std::array<float, 4> inverse_extents = {};
    std::array<float, 4> depth_bias = {};
    std::array<float, 4> transition_widths = {};
    std::array<float, 4> normal_offsets = {};
    // Bit masks: valid cascades, and cascades that grass casts into. Then the filter
    // of R5SunQualitySettings, and the size of a shadow map of R4.
    std::array<std::uint32_t, 4> settings = {};
};

struct R5GpuRainDropRecord
{
    std::array<float, 4> position_and_lifetime = {};
    std::array<float, 4> previous_and_speed = {};
    std::array<float, 4> direction_and_state = {};
    std::array<float, 4> impact_and_seed = {};
    std::array<float, 4> variation = {};
};

struct R5GpuRainSplashRecord
{
    std::array<float, 4> position_and_age = {};
    std::array<float, 4> rotation_lifetime_scale_and_state = {};
};

struct R5GpuGeometryRecord
{
    std::uint32_t position_offset_bytes = 0;
    std::uint32_t normal_offset_bytes = 0;
    std::uint32_t uv0_offset_bytes = 0;
    std::uint32_t vegetation_offset_bytes = 0;
    std::uint32_t bone_index_offset_bytes = 0;
    std::uint32_t bone_weight_offset_bytes = 0;
    std::uint32_t vertex_stride_bytes = 0;
    std::uint32_t first_index = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t index_count = 0;
    std::uint32_t vertex_format = 0;
    std::uint32_t flags = 0;
    std::uint64_t vertex_address = 0;
};

inline constexpr std::uint16_t R5GpuNoTexture = 0xffffU;

struct R5GpuMaterialRecord
{
    std::uint16_t base_texture = 0;
    std::uint16_t normal_texture = R5GpuNoTexture;
    std::uint16_t normal_error_texture = R5GpuNoTexture;
    std::uint16_t lightmap_texture = R5GpuNoTexture;
    std::uint16_t detail_texture = R5GpuNoTexture;
    std::uint16_t detail_normal_texture = R5GpuNoTexture;
    std::uint16_t detail_normal_error_texture = R5GpuNoTexture;
    std::uint16_t light_texture = R5GpuNoTexture;
    // Color and normal of each terrain layer.
    std::array<std::array<std::uint16_t, 2>, 4> terrain_layers = {};
    // R4MaterialRecipe, R5GpuMaterial*, and r5_packed_material in the upper 8 bits.
    std::uint32_t flags = 0;
    float detail_scale = 1;
    std::array<std::uint32_t, 2> padding = {};
};

inline constexpr std::uint32_t R5GpuMaterialLightmapped = 1U << 8U;
inline constexpr std::uint32_t R5GpuMaterialRelief = 1U << 9U;
// Only the engine reads this one. The draws carry it to the shaders.
inline constexpr std::uint32_t R5GpuMaterialCutout = 1U << 10U;

// What the G-buffer keeps of a material: 5 bits for its coordinate, as R4, and 2 for its own
// light, which has the four values of r4_emissive_light. common/surface.hlsl reads it.
constexpr std::uint32_t r5_packed_material(float coordinate, float emissive_light) noexcept
{
    const std::uint32_t light =
        emissive_light < 0.f ? 3U : emissive_light > 1.f ? 2U : emissive_light > 0.f ? 1U : 0U;
    return static_cast<std::uint32_t>(coordinate * (31.f / 1.333333333f) + .5f) | light << 5U;
}

struct R5GpuLightRecord
{
    std::array<float, 4> position_and_range = {};
    std::array<float, 4> direction_and_cone = {0, -1, 0, 0};
    std::array<float, 4> color_and_specular = {};
    std::uint32_t type = 0;
    // First element of local_shadows. All spot lights have one, and point
    // lights with a shadow have six: +X, -X, +Y, -Y, +Z, -Z.
    std::uint32_t projection_index = R5GameplayInvalidIndex;
    // Material whose base texture a spot projects, or the invalid index.
    std::uint32_t projected_material = R5GameplayInvalidIndex;
    std::uint32_t padding = 0;
};

// Each shadow map of a lamp has a second image, which keeps the shadows of what never moves
// in the level. The first value copies it and draws all else on top.
inline constexpr std::uint32_t R5ShadowRedraw = 1U;
inline constexpr std::uint32_t R5ShadowRedrawAll = 3U;

// A view of a local light. The lights with a shadow map come first.
struct R5GpuLocalShadowRecord
{
    std::array<float, 16> view_projection = {};
    // Scale and offset from the clip space of the light to that of the atlas.
    std::array<float, 4> atlas_transform = {};
    // First and last texel of the tile.
    std::array<float, 4> tile_texels = {};
    // Axis of the light, and the texel size at a distance of one metre, which
    // is 0 without a shadow map.
    std::array<float, 4> axis_and_texel = {};
    // What this frame draws again: 0, R5ShadowRedraw, or R5ShadowRedrawAll.
    std::uint32_t redraw = 0;
    // The range of the light in its map. Nothing farther away casts a shadow.
    float far_distance = 0.f;
    // Where the GPU remembers whether the map is up to date.
    std::uint32_t state_index = 0;
    // R5SpotProjection::read_share.
    float read_share = 1.f;
};

struct R5CanonicalVertex
{
    // In the order in which vertex shaders need it: shadow maps of solid things read only
    // the first 16 bytes, and trees in the wind only 32. See vertex_pulling.hlsl.
    std::array<float, 3> position = {};
    float vegetation_rigidity = 0.f;
    std::array<float, 2> uv0 = {};
    std::uint32_t normal_hemi = 0xff80ff80U;
    // The upper byte of the next two belongs to LODs: the blend of two facets, and the
    // opacity.
    std::uint32_t tangent_lod_factor = 0x008080ffU;
    std::array<float, 2> lod_uv1 = {};
    std::uint32_t binormal_lod_opacity = 0xffff8080U;
    float lod_hemi = 1.f;

    bool operator==(const R5CanonicalVertex&) const = default;
};

// A vertex of an animated model before its bones move it; see skinning.hlsl.
struct R5GpuSkinnedVertex
{
    std::array<float, 3> position = {};
    std::array<float, 2> uv0 = {};
    // 10 bits for each axis.
    std::uint32_t normal = 0;
    std::uint32_t tangent = 0;
    std::uint32_t binormal = 0;
    // The fourth bone has the rest of the weights up to 1, as in R4.
    std::array<std::uint8_t, 4> bones = {};
    std::array<std::uint8_t, 4> weights = {};

    bool operator==(const R5GpuSkinnedVertex&) const = default;
};
static_assert(sizeof(R5GpuSkinnedVertex) == 40);

struct R5GpuSkinMatrix
{
    std::array<float, 4> row0 = {};
    std::array<float, 4> row1 = {};
    std::array<float, 4> row2 = {};

    bool operator==(const R5GpuSkinMatrix&) const = default;
};

struct R5GpuSkinBatch
{
    std::uint64_t source_address = 0;
    std::uint64_t target_address = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_bone = 0;
    std::uint32_t shadow_only = 0;
    std::uint32_t padding = 0;
};
static_assert(sizeof(R5GpuSkinBatch) == 32);

inline constexpr std::uint32_t R5SkinBatchVertices = 64;
// Vulkan guarantees this many groups of one dispatch: 4 million vertices.
inline constexpr std::uint32_t R5MaxSkinBatches = 65'535;

// CPU mirrors of common/abi_types.hlsl. These are uploaded without repacking.
struct R5GpuGrassBlade
{
    std::array<float, 3> position = {};
    float scale = 0.f;
    std::array<std::int16_t, 6> axes = {};
    std::uint32_t hemi_and_batch = 0;
};

struct R5SceneGrassBatch
{
    std::uint32_t geometry_index = R5GameplayInvalidIndex;
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::uint32_t index_count = 0;
    std::uint32_t blade_count = 0;
    std::array<float, 4> wind = {};
    std::array<float, 4> wave = {};
    // Of the model. If "low" is above "high", it is unknown.
    std::array<float, 3> box_low = {1.f, 1.f, 1.f};
    std::array<float, 3> box_high = {};
};

struct R5GpuGrassBatch
{
    std::uint64_t vertex_address = 0;
    std::uint32_t base_texture = 0;
    float packed_material = 0.f;
    std::array<float, 4> wind = {};
    std::array<float, 4> wave = {};
};

// The stock preset "extreme" shows about 57,000 blades at once.
inline constexpr std::size_t R5MaxGrassBlades = 131'072;
inline constexpr std::size_t R5MaxGrassBatches = 4'096;

// Neighbors of a batch that the GPU tests and draws together.
struct R5GpuGrassRun
{
    std::uint32_t first_blade = 0;
    std::uint32_t blade_count = 0;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::array<float, 3> box_low = {};
    float wind_x = 0.f;
    std::array<float, 3> box_high = {};
    float wind_z = 0.f;
};
inline constexpr std::uint32_t R5GrassRunBlades = 128;
inline constexpr std::size_t R5MaxGrassRuns =
    R5MaxGrassBlades / R5GrassRunBlades + R5MaxGrassBatches;

// The axes are the first two rows of a rotation; the third is their cross product.
inline R5GpuGrassBlade r5_grass_blade(const std::array<float, 3>& position, float scale,
    const std::array<float, 3>& x_axis, const std::array<float, 3>& y_axis, float hemi,
    std::uint32_t batch) noexcept
{
    const auto fraction = [](float value) {
        return static_cast<std::int16_t>(value * 32767.f + (value < 0.f ? -.5f : .5f));
    };
    return {position, scale, {fraction(x_axis[0]), fraction(x_axis[1]), fraction(x_axis[2]),
        fraction(y_axis[0]), fraction(y_axis[1]), fraction(y_axis[2])},
        static_cast<std::uint32_t>(hemi * 255.f + .5f) | batch << 8U};
}

struct R5GpuInstanceRecord
{
    std::array<float, 4> world_row0 = {};
    std::array<float, 4> world_row1 = {};
    std::array<float, 4> world_row2 = {};
    std::array<float, 4> previous_world_row0 = {};
    std::array<float, 4> previous_world_row1 = {};
    std::array<float, 4> previous_world_row2 = {};
    // World-space center.xyz and radius. A negative radius disables culling
    // when a transitional producer cannot yet provide conservative bounds.
    std::array<float, 4> bounding_sphere = {0, 0, 0, -1};
    // Also the light of an object; see R5InstanceRecord in abi_types.hlsl.
    std::array<float, 4> vegetation_color_scale = {};
    std::array<float, 4> vegetation_color_bias = {};
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::uint32_t skin_palette_offset = R5GameplayInvalidIndex;
    std::uint32_t flags = 0;
    std::uint32_t padding = 0;
};

// A box in the world around what an instance draws, wherever the wind moves it. The culling
// alone reads it. A negative extent is unknown.
struct R5GpuDrawBox
{
    std::array<float, 4> center = {};
    std::array<float, 4> extent = {-1, -1, -1, 0};
};

struct R5SceneDraw
{
    std::uint32_t geometry_index = R5GameplayInvalidIndex;
    std::uint32_t instance_index = R5GameplayInvalidIndex;
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t vertex_offset = 0;
    std::uint32_t family_index = 0;
    std::uint32_t flags = 0;
};

// Mirrors cull_classify.hlsl. Swaying trees belong to the level as well.
constexpr bool r5_never_moves(const R5SceneDraw& draw) noexcept
{
    return (draw.flags & (R5GameplayDrawLevel | R5GameplayDrawDynamicGeometry)) == R5GameplayDrawLevel &&
        (draw.family_index != static_cast<std::uint32_t>(R5GameplayShaderFamily::Tree) ||
            (draw.flags & R5GameplayDrawTreeStatic) != 0);
}

inline constexpr std::uint32_t R5GpuSurfaceCutout = 1U << 20U;
inline constexpr std::uint32_t R5GpuSurfaceRelief = 1U << 21U;

struct R5GpuDrawRecord
{
    std::uint64_t vertex_address = 0;
    std::uint32_t instance_and_material = 0;
    std::uint32_t flags = 0;
    // Base texture, family, and R5GpuSurface*.
    std::uint32_t surface = 0;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t vertex_offset = 0;
};

// What a R5GpuDrawRecord can hold of an instance and of a material.
inline constexpr std::uint32_t R5GpuDrawMaxIndex = 0xffffU;
static_assert(R5GameplayMaxDraws <= R5GpuDrawMaxIndex + 1U);

constexpr R5GpuDrawRecord r5_gpu_draw(const R5SceneDraw& draw, std::uint64_t vertex_address,
    const R5GpuMaterialRecord& material) noexcept
{
    return {vertex_address, draw.instance_index | draw.material_index << 16U, draw.flags,
        material.base_texture | draw.family_index << 16U |
            ((material.flags & R5GpuMaterialCutout) != 0 ? R5GpuSurfaceCutout : 0U) |
            ((material.flags & R5GpuMaterialRelief) != 0 ? R5GpuSurfaceRelief : 0U),
        draw.first_index, draw.index_count, draw.vertex_offset};
}

struct R5GpuIndirectDraw
{
    std::uint32_t vertex_count = 0;
    std::uint32_t instance_count = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t first_instance = 0;
};

struct R5GameplayDrawInput
{
    std::uint32_t geometry_index = R5GameplayInvalidIndex;
    std::uint32_t material_index = R5GameplayInvalidIndex;
    std::array<float, 16> world = {};
    std::array<float, 16> previous_world = {};
    std::array<float, 4> bounding_sphere = {0, 0, 0, -1};
    R5GpuDrawBox box;
    std::array<float, 4> vegetation_color_scale = {};
    std::array<float, 4> vegetation_color_bias = {};
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::int32_t vertex_offset = 0;
    R5GameplayShaderFamily family = R5GameplayShaderFamily::RigidOpaque;
    std::uint32_t flags = 0;
    // The first bone in the snapshot's skins. The mesh is then a skinned one.
    std::uint32_t skin_palette_offset = R5GameplayInvalidIndex;
    VertexLayout dynamic_vertex_layout = {};
    std::span<const std::byte> dynamic_vertex_bytes;
    std::span<const R5CanonicalVertex> dynamic_canonical_vertices;
    std::span<const std::uint32_t> dynamic_indices;
};

// The bounds of a tree belong to its rest position. "sway" is how far a wind of 1 moves the
// vertex that moves most, sideways; see r5_tree_sway.
inline void r5_add_room_for_wind(
    R5GameplayDrawInput& tree, float sway, float wind_x, float wind_z) noexcept
{
    if (tree.bounding_sphere[3] >= 0.f)
        tree.bounding_sphere[3] += sway * std::hypot(wind_x, wind_z);
    if (tree.box.extent[0] >= 0.f)
    {
        tree.box.extent[0] += sway * std::abs(wind_x);
        tree.box.extent[2] += sway * std::abs(wind_z);
    }
}

// The largest height above the root times the stiffness, as r5_grass_position uses them. The
// stiffness goes beyond 1, to 2.8 in Agroprom. "up" gives the height in the world.
float r5_tree_sway(std::span<const std::byte> vertices, const float (&up)[3]) noexcept;

struct R5GameplaySceneSnapshot
{
    R5GpuFrameData frame;
    R5GpuSunShadowData sun_shadow;
    std::vector<R5GpuLightRecord> lights;
    std::vector<R5GpuLocalShadowRecord> local_shadows;
    std::vector<R5GpuInstanceRecord> instances;
    // One for each instance.
    std::vector<R5GpuDrawBox> boxes;
    std::vector<R5SceneDraw> draws;
    // Ordered by batch.
    std::vector<R5GpuGrassBlade> grass_blades;
    std::vector<R5SceneGrassBatch> grass_batches;
    std::vector<R5GpuGeometryRecord> dynamic_geometries;
    std::vector<R5CanonicalVertex> dynamic_vertices;
    std::vector<std::uint16_t> dynamic_indices;
    // Of all draws in the water stream. Without them, water can cover the screen.
    std::vector<R5GpuDrawBox> water_boxes;
    // See r5_water_source. All zero if no water is on the screen.
    std::array<float, 4> water_source = {};
    // The bones of all animated models of the frame.
    std::vector<R5GpuSkinMatrix> skins;
    // Dense fallback commands. The cull node overwrites/compacts these before
    // graphics consumes them; keeping them here makes empty/culling-disabled
    // frames deterministic.
    std::vector<R5GpuIndirectDraw> indirect_draws;
    // Whether the frame draws the map along the falling drops again, and which cell of
    // the wet map. Otherwise they stay as they are.
    bool draws_drop_map = true;
    std::optional<R5WetMap::Cell> wet_cell;
    // Inputs that the runtime rebuild left out because they were invalid.
    std::uint32_t omitted_draws = 0;
};

constexpr R5OrderedStream r5_draw_stream(std::uint32_t draw_flags) noexcept
{
    return static_cast<R5OrderedStream>(
        (draw_flags >> R5GameplayDrawStreamShift) & 7U);
}

struct R5DrawRange
{
    std::uint32_t first = 0;
    std::uint32_t end = 0;
};

// The draws of one stream. R5OrderedStream::None selects those for GPU culling.
R5DrawRange r5_stream_draws(std::span<const R5SceneDraw> draws,
    R5OrderedStream stream) noexcept;

// Element of a level or model texture list, which separates names with commas.
constexpr std::string_view r4_listed_texture(
    std::string_view list, std::size_t index) noexcept
{
    for (; index != 0; --index)
    {
        const std::size_t separator = list.find(',');
        if (separator == std::string_view::npos)
            return {};
        list.remove_prefix(separator + 1);
    }
    return list.substr(0, list.find(','));
}

// s_hemi of R4 uber_deffer. Level lists name the base texture, the lightmap,
// and the hemisphere lightmap, whose name starts with "lmap".
constexpr std::string_view r4_hemisphere_lightmap(std::string_view list) noexcept
{
    const std::string_view name = r4_listed_texture(list, 2);
    return name.starts_with("lmap") ? name : std::string_view{};
}

// R4 packs a texture's .thm material, (material + 0.5) / 4, into five G-buffer
// bits. The unpacked value addresses the material axis of s_material.
constexpr float r4_material_coordinate(float thm_material) noexcept
{
    constexpr float range = 1.333333333f;
    const float coordinate = thm_material < 5.f ?
        (thm_material + .5f) / 4.f : thm_material;
    const auto packed = static_cast<std::uint32_t>(coordinate / range * 31.f) & 31U;
    return static_cast<float>(packed) / 31.f * range;
}

// R4 passes the sky and cloud colors as D3DCOLOR vertices. sky2.vs and
// clouds.vs read them without the swizzle that every other shader applies, so
// Direct3D 11 delivers 8-bit values with red and blue exchanged.
std::array<float, 4> r4_unswizzled_vertex_color(
    float red, float green, float blue, float alpha) noexcept;

// The console settings behind R4's combine_2 and its bloom.
struct R5PictureSettings
{
    float exposure = 1.f;
    float gamma = 1.f;
    float saturation = 1.f;
    std::array<float, 3> color_grading = {};
    // Corners, center, size of the corners.
    std::array<float, 3> vignette = {};
    // r2_tnmp_onoff, a to f, w, exposure, and gamma.
    bool film_curve = false;
    std::array<float, 6> film = {.205f, .35f, .55f, .2f, .02f, .15f};
    float film_white = 7.5f;
    float film_exposure = 7.f;
    float film_gamma = .25f;
    // r2_ls_bloom_fast reads an unbound texture in R4, so its bloom is black.
    bool fast_bloom = false;
    float bloom_threshold = 1.f;
    float bloom_kernel = 3.f;
    float bloom_scale = .7f;
};

// Also switches the bloom off when even a white picture would round it to
// nothing, as the settings of stock Anomaly do.
void store_r4_corrections(const R5PictureSettings& settings, float aspect,
    R5GpuFrameData& frame) noexcept;

// What the game asks of the whole picture: damage, radiation, drunkenness, psi
// storms, and so on. Colors have 8 bits.
struct R5ScreenEffects
{
    float blur = 0.f;
    float gray = 0.f;
    std::array<float, 2> duality = {};
    float noise = 0.f;
    float noise_scale = 1.f;
    float noise_fps = 25.f;
    std::array<float, 3> color_base = {127.f / 255.f, 127.f / 255.f, 127.f / 255.f};
    std::array<float, 3> color_gray = {85.f / 255.f, 85.f / 255.f, 85.f / 255.f};
    std::array<float, 3> color_add = {};
    float color_map_influence = 0.f;
    float color_map_interpolate = 0.f;
};

// Moves the noise at its own rate, R4 u_calc_tc_noise.
class R5NoiseShift
{
public:
    // random(n) returns a number from 0 to n - 1.
    template <typename Random>
    std::array<std::uint32_t, 2> advance(const R5ScreenEffects& effects, float time_delta,
        const std::array<std::uint32_t, 2>& tile, Random random)
    {
        remaining_ -= time_delta;
        if (remaining_ < 0.f)
        {
            shift_ = {random(tile[0]), random(tile[1])};
            const float period = 1.f / effects.noise_fps;
            // A loop as in R4 would not end after a long pause.
            remaining_ += (std::floor(-remaining_ / period) + 1.f) * period;
        }
        return shift_;
    }

private:
    float remaining_ = .01f;
    std::array<std::uint32_t, 2> shift_ = {};
};

// Pixels that one copy of the noise texture covers.
std::array<std::uint32_t, 2> r4_noise_tile(const R5ScreenEffects& effects,
    std::uint32_t texture_width, std::uint32_t texture_height) noexcept;

// R4 phase_pp. Even without any effect R4 multiplies the picture by 254/255.
void store_r4_screen_effects(const R5ScreenEffects& effects,
    const std::array<std::uint32_t, 2>& resolution,
    const std::array<std::uint32_t, 2>& noise_tile,
    const std::array<std::uint32_t, 2>& noise_shift, R5GpuFrameData& frame) noexcept;

struct R5WetSurfaces
{
    float rain_density = 0.f;
    // Vertical, in radians.
    float field_of_view = 0.f;
    // Width divided by height.
    float aspect = 1.f;
    // r3_dynamic_wet_surfaces_far and _sm_res.
    float far_distance = 30.f;
    std::uint32_t map_size = 256;
};

// The blur of R4 render_rain, whose map spans the view, on the cells of R5WetMap.
void store_r4_wet_surfaces(const R5WetSurfaces& settings, const R5WetMap& map,
    const std::optional<R5WetMap::Cell>& cell, R5GpuFrameData& frame) noexcept;

// The r2_tonemap settings of R4's console.
struct R5ExposureSettings
{
    float middle_gray = 1.f;
    float low_luminance = .4f;
    // r2_tonemap_amount, or 0 with r2_tonemap off.
    float amount = .7f;
    float adaptation = 1.f;
};

// CPU half of R4 phase_luminance. R4 adapts at the end of a frame; the GPU half
// runs at the start of the next one and needs the parameters of the former.
class R5ExposureFeedback
{
public:
    // Returns the parameters of the previous call, then advances one frame. At once
    // means that the brightness fits the next picture without a transition.
    std::array<float, 4> advance(
        const R5ExposureSettings& settings, float time_delta, bool at_once = false) noexcept;

private:
    float weight_ = .5f;
    std::array<float, 4> parameters_ = {1, 0, 1, .5f};
};

// Places a sprite that faces the camera on the screen: the clip-space center,
// and the horizontal and vertical extent. A sprite behind the camera has none.
std::array<float, 4> r5_screen_sprite(const std::array<float, 16>& view_projection,
    const std::array<float, 3>& center, const std::array<float, 3>& right,
    const std::array<float, 3>& up) noexcept;

void store_r5_gameplay_matrix(const float* row_vector_matrix,
    std::array<float, 16>& shader_matrix) noexcept;

// Stores the full 4x4 inverse of a projective row-vector matrix for
// mul(matrix, float4(ndc.xy, 1 - depth, 1)). With the engine's 5 mm near plane
// most of the scene sits just below depth 1, where 1 - depth is exact but a
// float inverse fed with depth itself cancels catastrophically. Returns false,
// leaving the output untouched, when the matrix is singular.
bool store_r5_gameplay_inverse_matrix(const float* row_vector_matrix,
    std::array<float, 16>& shader_matrix) noexcept;

bool canonicalize_r5_gameplay_vertex(VertexLayout layout,
    const std::byte* source, R5CanonicalVertex& vertex) noexcept;

bool build_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics);

// Runtime-only builder. It preserves vector capacities between frames. An
// invalid draw is omitted and counted instead of failing the frame; diagnostics
// then describes the first omission. Callers must publish only a successful
// result.
bool rebuild_r5_gameplay_scene_snapshot(
    std::span<const R5GameplayDrawInput> inputs,
    R5GameplaySceneSnapshot& snapshot, std::string& diagnostics);

// The part of the screen that the draws of the distortion stream can cover, in pixels:
// the first ones, and the ones after the last. All of it for the glass of a gas mask, and
// if the place of a draw is not known.
std::array<float, 4> r5_distortion_area(const R5GameplaySceneSnapshot& scene) noexcept;

// The scene that the distorted pixels can show. They move by up to 1/40 of the screen.
std::array<float, 4> r5_distortion_source(const R5GpuFrameData& frame) noexcept;

// The part of the scene that the water can show, in pixels as above.
std::array<float, 4> r5_water_source(const R5GameplaySceneSnapshot& scene) noexcept;

// Leaves only the camera and environment, for a frame without a world scene.
void clear_r5_gameplay_scene_content(R5GameplaySceneSnapshot& snapshot) noexcept;

// Drops draws whose GPU resources are unusable. Remaining draws keep their
// instance and dynamic-geometry indices. Returns the number of omitted draws.
template <typename Usable>
std::uint32_t omit_unusable_r5_gameplay_draws(
    R5GameplaySceneSnapshot& snapshot, Usable usable)
{
    const std::uint32_t omitted = static_cast<std::uint32_t>(
        std::erase_if(snapshot.draws,
            [&usable](const R5SceneDraw& draw) { return !usable(draw); }));
    if (omitted == 0)
        return 0;
    snapshot.indirect_draws.clear();
    for (const R5SceneDraw& draw : snapshot.draws)
    {
        snapshot.indirect_draws.push_back({draw.index_count, 1, 0,
            static_cast<std::uint32_t>(snapshot.indirect_draws.size())});
    }
    snapshot.frame.rain_simulation[1] =
        static_cast<std::uint32_t>(snapshot.draws.size());
    return omitted;
}
} // namespace xray::render::r5

static_assert(sizeof(xray::render::r5::R5GpuInstanceRecord) == 160);
static_assert(sizeof(xray::render::r5::R5GpuFrameData) == 1408);
static_assert(sizeof(xray::render::r5::R5GpuSunShadowData) == 288);
static_assert(sizeof(xray::render::r5::R5GpuRainDropRecord) == 80);
static_assert(sizeof(xray::render::r5::R5GpuRainSplashRecord) == 32);
static_assert(sizeof(xray::render::r5::R5GpuGeometryRecord) == 56);
static_assert(sizeof(xray::render::r5::R5GpuDrawRecord) == 32);
static_assert(sizeof(xray::render::r5::R5GpuGrassBlade) == 32);
static_assert(sizeof(xray::render::r5::R5GpuGrassBatch) == 48);
static_assert(sizeof(xray::render::r5::R5GpuGrassRun) == 48);
static_assert(sizeof(xray::render::r5::R5GpuIndirectDraw) == 16);
static_assert(sizeof(xray::render::r5::R5GpuMaterialRecord) == 48);
static_assert(sizeof(xray::render::r5::R5GpuLightRecord) == 64);
static_assert(sizeof(xray::render::r5::R5GpuLocalShadowRecord) == 128);
static_assert(sizeof(xray::render::r5::R5CanonicalVertex) == 48);
