#ifndef XRAY_R5_ABI_TYPES_HLSL
#define XRAY_R5_ABI_TYPES_HLSL

#include "common/abi_version.hlsl"

static const uint XRAY_R5_INVALID_INDEX = 0xffffffffu;
static const uint XRAY_R5_DRAW_DOMAIN_MASK = 3u;
static const uint XRAY_R5_DRAW_DOMAIN_WORLD = 0u;
static const uint XRAY_R5_DRAW_DOMAIN_HUD = 1u;
static const uint XRAY_R5_DRAW_DOMAIN_CAMERA_HUD = 2u;
// The frame brings the vertices, as for the marks on walls.
static const uint XRAY_R5_DRAW_DYNAMIC_GEOMETRY = 4u;
static const uint XRAY_R5_DRAW_TREE_STATIC = 8u;
// The camera, or the shadow maps, skip the draw.
static const uint XRAY_R5_DRAW_SHADOW_ONLY = 1u << 4u;
// Not for shadows. Together with SHADOW_ONLY: for the shadows of lamps, but not for the sun.
static const uint XRAY_R5_DRAW_CAMERA_ONLY = 1u << 5u;
// The second half of the triangles is the first one turned around. Only for draws in
// the G-buffer; for the others, forward_blend.hlsl uses this bit.
static const uint XRAY_R5_DRAW_COPIES = 1u << 6u;
// The camera also sees the back of the triangles. The upper byte of the tangent is the sky
// light there. Only for cutouts in the G-buffer, as above.
static const uint XRAY_R5_DRAW_TWO_SIDED = 1u << 7u;
// R4 draws detail textures only up to a distance.
static const uint XRAY_R5_DRAW_NEAR = 1u << 16u;
// The instance holds the light that reaches an object.
static const uint XRAY_R5_DRAW_OBJECT_LIGHT = 1u << 20u;
// Geometry of the level, which does not move.
static const uint XRAY_R5_DRAW_LEVEL = 1u << 21u;
// Bits 17 to 20 are taken. Draws in the local shadow streams carry the index
// of their shadow map above them, which leaves room for 1024.
static const uint XRAY_R5_DRAW_SHADOW_SHIFT = 22u;
// The capacity of each GPU draw stream.
static const uint XRAY_R5_MAX_DRAWS = 65536u;
static const uint XRAY_R5_MAX_LIGHTS = 256u;
// FrameLightType::Spot. The other local lights shine to all sides.
static const uint XRAY_R5_LIGHT_SPOT = 2u;
// materialSamplers repeat their texture with the filter of the settings, except for these.
static const uint XRAY_R5_SAMPLER_CLAMP = 1u;
static const uint XRAY_R5_SAMPLER_POINT_CLAMP = 2u;
// Repeats without anisotropy, like smp_linear of R4. After the hands, the level and the
// grass, R4 switches anisotropy off for all samplers, also for smp_base.
static const uint XRAY_R5_SAMPLER_LINEAR = 3u;
// Compares with a shadow map. Only for a SamplerComparisonState.
static const uint XRAY_R5_SAMPLER_SHADOW = 4u;
// Repeat with the filter that r5_map_filters gives to this kind of map.
static const uint XRAY_R5_SAMPLER_DETAIL = 5u;
static const uint XRAY_R5_SAMPLER_BUMP = 6u;
// The error of a bump map, and all bump maps of details and of the terrain layers.
static const uint XRAY_R5_SAMPLER_FINE_BUMP = 7u;
static const uint XRAY_R5_SAMPLER_TERRAIN_MASK = 8u;
// Leaves, grass and other surfaces with holes.
static const uint XRAY_R5_SAMPLER_CUTOUT = 9u;
// HUD domains render into the first 2% of the depth range so that they never
// intersect the world. Reconstruction must undo this before unprojecting.
static const float XRAY_R5_HUD_DEPTH_SCALE = 0.02;
static const uint XRAY_R5_FAMILY_RIGID_OPAQUE = 0u;
static const uint XRAY_R5_FAMILY_RIGID_ALPHA_TEST = 1u;
static const uint XRAY_R5_FAMILY_SKINNED_OPAQUE = 2u;
static const uint XRAY_R5_FAMILY_SKINNED_ALPHA_TEST = 3u;
static const uint XRAY_R5_FAMILY_TREE = 4u;
static const uint XRAY_R5_FAMILY_TERRAIN = 5u;
static const uint XRAY_R5_FAMILY_HUD = 6u;
static const uint XRAY_R5_FAMILY_LOD = 7u;
static const uint XRAY_R5_FAMILY_DETAIL = 8u;
static const uint XRAY_R5_FAMILY_PARTICLE = 9u;

struct R5FrameData
{
    row_major float4x4 viewProjection;
    // Clip-to-world matrices take (ndc.xy, 1 - depth, 1), not raw depth.
    // Use r5_world_position instead of multiplying by them directly.
    row_major float4x4 inverseViewProjection;
    row_major float4x4 previousViewProjection;
    // These four measure positions from the camera; see r5_draw_origin.
    row_major float4x4 hudViewProjection;
    row_major float4x4 cameraHudViewProjection;
    row_major float4x4 inverseHudViewProjection;
    row_major float4x4 inverseCameraHudViewProjection;
    float4 cameraPosition;
    float4 resolutionAndInvResolution;
    float4 timeAndFrame;
    float4 fogParameters;
    float4 fogColor;
    float4 windDirectionAndStrength;
    float4 vegetationWave;
    // rgb: ambient light, w: PDA display factor.
    float4 environmentAmbient;
    float4 environmentHemi;
    // a: specular strength, as in R5LightRecord.
    float4 sunColor;
    // w: 1 if the sun reaches the view for certain; see r5_sun_reaches_view of the engine.
    float4 sunDirection;
    float4 skyColorAndWeight;
    float4 skyRotationAndPadding;
    float4 cloudsColor;
    float4 rainColorAndDensity;
    float4 weatherWind;
    row_major float4x4 rainViewProjection;
    row_major float4x4 inverseRainViewProjection;
    // The cells of the wet map: xy: the first one, along x and z. z: a bit for each
    // place that is drawn.
    float4 wetCells;
    float4 rainDirectionAndBias;
    uint4 rainSimulation;
    // R4 MiddleGray: numerator, luminance factor, offset, easing weight.
    float4 displayParameters;
    // Light count, soft particles, soft water, whether the frame shows a world.
    uint4 rendererSettings0;
    // x: r2_smaa, 0 is off. y: bloom, 1 is visible only where the image is
    // distorted. z: something distorts the image.
    // w: number of localShadows to search for shadow maps.
    uint4 rendererSettings1;
    // Weather light without the deferred scales, for forward shading as in R4.
    // The last components are the R4 water intensity, and x (aiming progress)
    // and z (HUD FOV) of R4 m_hud_params.
    float4 forwardAmbientAndWater;
    float4 forwardHemi;
    float4 forwardSun;
    // The sprite of the sun on the screen; see r5_screen_sprite.
    float4 sunDisc;
    float4 sunDiscColor;
    // Full-screen effects of the game, R4 phase_pp. a: share without noise.
    float4 effectColor;
    // a: share that keeps its color.
    float4 effectGray;
    // a: share of the color maps.
    float4 effectAdd;
    // xy: distance of double vision, z: blur in pixels, w: second color map.
    float4 effectShift;
    // Offset and repetitions of the noise texture.
    float4 effectNoise;
    // R4 combine_2: brightness, gamma, saturation, and whether the second tone
    // curve is on.
    float4 imageCorrections;
    float4 colorGrading;
    // Darkness of the corners and of the center, and size of the corners.
    float4 vignette;
    // Uncharted2: a to d, then e, f, white, and exposure.
    float4 filmCurve0;
    float4 filmCurve1;
    // x: gamma of that curve, y: bloom threshold.
    float4 filmGammaAndBloom;
    // Weights of a texel and the seven before it, along x and along y.
    float4 bloomWeights[4];
    // Screen of the 3D PDA, R4 pda_params: opacity, disturbance, brightness.
    float4 pdaScreen;
    // x: light that the air scatters along a whole view ray, y: samples.
    float4 sunShafts;
    // One cell of the map of what lies open to the rain, seen from straight above. All
    // cells have the same size and depth. See R5WetMap.
    row_major float4x4 wetViewProjection;
    // R4 dynamic wet surfaces. x: rain density, 0 is off. z: blur in metres.
    // w: depth bias.
    float4 wetSurfaces;
    // Glass of the gas mask. x: it is worn, y: amount of rain drops, z: their
    // speed, w: strength of the reflection.
    float4 visor;
    // x: distance of the focus. y and z: 1 over the way from there to full blur, far
    // and near; 0 and 0 are off. w: distance of the sky.
    float4 depthOfField;
    // The pixels that something distorts: the first ones, and the ones after the last.
    float4 distortionArea;
};

// Scale of all light before the tone curve. It survives between frames.
struct R5ExposureState
{
    float applied;
    float latest;
    uint started;
    uint pad0;
};

struct R5LuminanceTile
{
    float luminance;
};

// 8 bits each for red, green, blue, and the brightness above the threshold.
struct R5BloomTexel
{
    uint color;
};

struct R5SunShadowData
{
    row_major float4x4 viewProjection0;
    row_major float4x4 viewProjection1;
    row_major float4x4 viewProjection2;
    float4 splitDistances;
    float4 inverseExtents;
    float4 depthBias;
    float4 transitionWidths;
    float4 normalOffsets;
    // x: valid cascades, y: cascades that grass casts into; one bit each.
    // z: filter, 1 is the four nearest texels, more are the samples of the soft shadows
    // of the sun, and 3x3 texels for lamps. w: texels of a shadow map of R4.
    uint4 settings;
};

struct R5RainDropRecord
{
    float4 positionAndLifetime;
    float4 previousAndSpeed;
    float4 directionAndState;
    float3 impactPosition;
    uint seed;
    float3 variation;
    uint epoch;
};

struct R5RainSplashRecord
{
    float3 position;
    float age;
    float rotation;
    float lifetime;
    float scale;
    uint state;
};

float4x4 r5_draw_view_projection(R5FrameData frame, uint flags)
{
    uint domain = flags & XRAY_R5_DRAW_DOMAIN_MASK;
    if (domain == XRAY_R5_DRAW_DOMAIN_HUD)
        return frame.hudViewProjection;
    if (domain == XRAY_R5_DRAW_DOMAIN_CAMERA_HUD)
        return frame.cameraHudViewProjection;
    return frame.viewProjection;
}

// The point from which r5_draw_view_projection measures. The near plane of the
// hands is 5 mm away. Far from the origin of a level, positions in world space
// would round the depth by more than the gap between a screen and its device.
float3 r5_draw_origin(R5FrameData frame, uint flags)
{
    return (flags & XRAY_R5_DRAW_DOMAIN_MASK) == XRAY_R5_DRAW_DOMAIN_WORLD ?
        0.0 : frame.cameraPosition.xyz;
}

float4 r5_draw_clip_position(R5FrameData frame, uint flags, float3 worldPosition)
{
    return mul(r5_draw_view_projection(frame, flags),
        float4(worldPosition - r5_draw_origin(frame, flags), 1.0));
}

float4 r5_apply_draw_depth_range(float4 clipPosition, uint flags)
{
    if ((flags & XRAY_R5_DRAW_DOMAIN_MASK) != XRAY_R5_DRAW_DOMAIN_WORLD)
        clipPosition.z *= XRAY_R5_HUD_DEPTH_SCALE;
    return clipPosition;
}

float3 r5_unproject(float4x4 inverseViewProjection, float2 ndc, float depth)
{
    float4 world = mul(inverseViewProjection, float4(ndc, 1.0 - depth, 1.0));
    return world.xyz / world.w;
}

// The projection that drew a pixel of the opaque scene. Only the hands are this near.
// Their two projections share the near and far planes, so the view depth does not depend
// on which of them it was. The world has another near plane.
uint r5_depth_domain(float depth)
{
    return depth < XRAY_R5_HUD_DEPTH_SCALE ? XRAY_R5_DRAW_DOMAIN_HUD : XRAY_R5_DRAW_DOMAIN_WORLD;
}

// Inverse of r5_draw_clip_position followed by r5_apply_draw_depth_range.
float3 r5_world_position(R5FrameData frame, uint domain, float2 ndc,
    float depth)
{
    if (domain == XRAY_R5_DRAW_DOMAIN_HUD)
        return frame.cameraPosition.xyz + r5_unproject(
            frame.inverseHudViewProjection, ndc, depth / XRAY_R5_HUD_DEPTH_SCALE);
    if (domain == XRAY_R5_DRAW_DOMAIN_CAMERA_HUD)
        return frame.cameraPosition.xyz + r5_unproject(
            frame.inverseCameraHudViewProjection, ndc, depth / XRAY_R5_HUD_DEPTH_SCALE);
    return r5_unproject(frame.inverseViewProjection, ndc, depth);
}

// Where R4 lights a pixel. Its G-buffer keeps only the view depth, and it finds the
// rest with the projection of the world, also for the hands. Their field of view is
// narrower, so the hands lie farther from the middle of the view here. The game moves
// the lights that they hold in the same way (Device.hud_to_world).
float3 r5_lit_position(R5FrameData frame, uint domain, float2 ndc, float depth)
{
    float3 position = r5_world_position(frame, domain, ndc, depth);
    if (domain == XRAY_R5_DRAW_DOMAIN_WORLD)
        return position;
    float4 clip = mul(frame.viewProjection, float4(position, 1.0));
    return r5_unproject(frame.inverseViewProjection, ndc, clip.z / clip.w);
}

struct R5GeometryRecord
{
    uint positionOffsetBytes;
    uint normalOffsetBytes;
    uint uv0OffsetBytes;
    uint vegetationOffsetBytes;
    uint boneIndexOffsetBytes;
    uint boneWeightOffsetBytes;
    uint vertexStrideBytes;
    // In the index buffer of the scene.
    uint firstIndex;
    uint vertexCount;
    uint indexCount;
    uint vertexFormat;
    uint flags;
    uint64_t vertexAddress;
};

struct R5InstanceRecord
{
    float4 worldRow0;
    float4 worldRow1;
    float4 worldRow2;
    float4 previousWorldRow0;
    float4 previousWorldRow1;
    float4 previousWorldRow2;
    float4 boundingSphere;
    // Objects keep R4's CROS_impl light here. xyz: the sky light through the
    // positive and the negative faces of a cube. w: L_material.x and .y, the sky
    // and the sun of forward shading.
    float4 vegetationColorScale;
    float4 vegetationColorBias;
    uint materialIndex;
    uint skinPaletteOffset;
    uint flags;
    uint pad0;
};

// Around what an instance draws, wherever the wind moves it. A negative extent is unknown.
struct R5DrawBox
{
    float4 center;
    float4 extent;
};

// A piece of grass. The scene holds tens of thousands of them.
struct R5GrassBlade
{
    float3 position;
    float scale;
    // Two rows of the rotation, as six signed 16-bit fractions.
    uint3 axes;
    // 8 bits of sky light, then the index of the batch.
    uint hemiAndBatch;
};

// The pieces of one model that sway in the same way. One draw covers them.
struct R5GrassBatch
{
    uint64_t vertexAddress;
    uint baseTexture;
    // As in R5Material.
    float packedMaterial;
    // R4 dir2D and wave.
    float4 wind;
    float4 wave;
};

// Up to XRAY_R5_GRASS_RUN_BLADES neighbors of a batch, which are tested and drawn together.
static const uint XRAY_R5_GRASS_RUN_BLADES = 128u;
struct R5GrassRun
{
    uint firstBlade;
    uint bladeCount;
    uint firstIndex;
    uint indexCount;
    // The box of the model. If "low" is above "high", it is unknown.
    float3 low;
    float windX;
    float3 high;
    float windZ;
};

// The first two rows of the rotation of a blade. The third is their cross product.
void r5_grass_axes(R5GrassBlade blade, out float3 axisX, out float3 axisY)
{
    int3 low = asint(blade.axes << 16) >> 16;
    int3 high = asint(blade.axes) >> 16;
    axisX = float3(low.x, high.x, low.y) / 32767.0;
    axisY = float3(high.y, low.z, high.z) / 32767.0;
}

struct R5DrawRecord
{
    // Of the first vertex.
    uint64_t vertexAddress;
    // 16 bits for the instance, then 16 for the material.
    uint instanceAndMaterial;
    uint flags;
    // What the culling and the shadow maps need of the material, so that they do not read
    // it: 16 bits for the base texture, 4 for the family, then XRAY_R5_SURFACE_*.
    uint surface;
    // In the index buffer of the scene.
    uint firstIndex;
    uint indexCount;
    int vertexOffset;
};

// The surface has holes, or a relief.
static const uint XRAY_R5_SURFACE_CUTOUT = 1u << 20u;
static const uint XRAY_R5_SURFACE_RELIEF = 1u << 21u;

uint r5_draw_instance(R5DrawRecord draw) { return draw.instanceAndMaterial & 0xffffu; }
uint r5_draw_material(R5DrawRecord draw) { return draw.instanceAndMaterial >> 16u; }
uint r5_draw_texture(R5DrawRecord draw) { return draw.surface & 0xffffu; }
uint r5_draw_family(R5DrawRecord draw) { return (draw.surface >> 16u) & 15u; }

// Two textures in each number, 16 bits each. Whole vectors, because Intel Xe reads four
// numbers in one step, but fewer with a message for each. Terrain lies between the others,
// because Mesa would join them to eight numbers, and then handles them for each pixel.
// See r5_material.
struct R5MaterialRecord
{
    uint4 textures;
    // The color and the normal of each layer.
    uint4 terrain;
    // Flags: R4MaterialRecipe in 8 bits, then XRAY_R5_MATERIAL_*. The upper 8 bits are the
    // alpha of the material image of the G-buffer. Then the scale of the details.
    uint4 rest;
};
static const uint XRAY_R5_MATERIAL_LIGHTMAPPED = 1u << 8u;
static const uint XRAY_R5_MATERIAL_RELIEF = 1u << 9u;
static const uint XRAY_R5_NO_TEXTURE = 0xffffu;

struct R5Material
{
    uint baseTexture;
    // XRAY_R5_NO_TEXTURE without a texture, like the next two and the error textures. An
    // error texture holds what compression took from a normal. Terrain has its mask here.
    uint normalTexture;
    uint detailTexture;
    uint detailNormalTexture;
    uint lightmapTexture;
    uint normalErrorTexture;
    uint detailNormalErrorTexture;
    // The baked light of a lightmapped forward surface.
    uint lightTexture;
    uint flags;
    float detailScale;
    // Alpha of the material image of the G-buffer.
    float packedMaterial;
};

R5Material r5_material(R5MaterialRecord record)
{
    R5Material material;
    material.baseTexture = record.textures.x & 0xffffu;
    material.normalTexture = record.textures.x >> 16u;
    material.normalErrorTexture = record.textures.y & 0xffffu;
    material.lightmapTexture = record.textures.y >> 16u;
    material.detailTexture = record.textures.z & 0xffffu;
    material.detailNormalTexture = record.textures.z >> 16u;
    material.detailNormalErrorTexture = record.textures.w & 0xffffu;
    material.lightTexture = record.textures.w >> 16u;
    material.flags = record.rest.x;
    material.detailScale = asfloat(record.rest.y);
    material.packedMaterial = float(record.rest.x >> 24u) / 255.0;
    return material;
}

struct R5SkinMatrix
{
    float4 row0;
    float4 row1;
    float4 row2;
};

// Up to 64 vertices that move with the same bones.
struct R5SkinBatch
{
    uint64_t sourceAddress;
    uint64_t targetAddress;
    uint vertexCount;
    // In the matrices of the frame.
    uint firstBone;
    // Not 0 if only shadow maps show the vertices. They need no directions.
    uint shadowOnly;
    uint padding;
};

struct R5LightRecord
{
    float4 positionAndRange;
    float4 directionAndCone;
    // a: R4 u_diffuse2s, the strength of the specular response.
    float4 colorAndSpecular;
    uint type;
    // First element of localShadows. All spot lights have one, and point
    // lights with a shadow have six: +X, -X, +Y, -Y, +Z, -Z.
    uint projectionIndex;
    // Material whose base texture a spot projects, or the invalid index.
    uint projectedMaterial;
    uint pad0;
};

// What a cell of the screen shows, as if the hands belonged to the world.
struct R5CellDepths
{
    // 1 if the cell shows only the sky.
    float nearest;
    float farthest;
    // 1 if the cell shows any sky, else 0.
    float sky;
};

// One bit for each light that can reach the tile of the screen.
struct R5LightTile
{
    uint lights[8];
};

// A view of a local light. The lights with a shadow map come first.
struct R5LocalShadowRecord
{
    row_major float4x4 viewProjection;
    // Scale and offset from the clip space of the light to that of the atlas.
    float4 atlasTransform;
    // First and last texel of the tile.
    float4 tileTexels;
    // Axis of the light, and the texel size at a distance of one metre, which
    // is 0 without a shadow map.
    float4 axisAndTexel;
    // Whether the map is out of date: 1 for its second image, and 3 for both. See
    // R5ShadowViewState.
    uint redraw;
    // The range of the light in its map. Nothing farther away casts a shadow.
    float farDistance;
    // Element of the shadow view states. It stays while the map stays.
    uint stateIndex;
    // The lights read only this part of the width and the height, around the middle.
    float readShare;
};

// What the GPU remembers of a shadow map. A map that is out of date waits until
// it can darken something that the camera sees.
//
// Each map has two images. The first one keeps the shadows of what never moves in the
// level. The lamps use the second one, a copy of the first one with all else on top.
// The first one does not wait, because only the frame that asks for it has the walls.
struct R5ShadowViewState
{
    uint outdated;
    uint needed;
};

// A light with shadow maps that are out of date and wait for a pixel that needs them.
struct R5WaitingLight
{
    // Where its light ends.
    float4 sphere;
    uint light;
    // In localShadows. A spot light has one view, the others six.
    uint firstView;
    uint spot;
    // A bit for each view that waits.
    uint views;
};
static const uint XRAY_R5_MAX_SHADOWED_LIGHTS = 64u;

struct R5ShadowSearch
{
    R5WaitingLight lights[XRAY_R5_MAX_SHADOWED_LIGHTS];
    uint count;
    uint3 pad0;
    // A bit for each view that a pixel needs.
    uint found[XRAY_R5_MAX_SHADOWED_LIGHTS];
};

bool r5_draws_shadow_view(R5ShadowViewState state)
{
    return state.outdated != 0u && state.needed != 0u;
}

// "redraw" of a R5LocalShadowRecord.
bool r5_draws_level_shadow(uint redraw)
{
    return (redraw & 2u) != 0u;
}

// What the frame reads of a shadow map of the sun; see sun_views.hlsl. Integers, because
// all threads lower them at once.
struct R5SunViewState
{
    // In the clip space of the map: the smallest x and y, minus the largest x and y.
    int4 edges;
    // Minus the largest depth.
    int farthest;
    // Of the first map, for all of them: whether a pixel can see the sky at all.
    uint seesSky;
    // The same, in a frame without the casters of the sun. Then nothing is in the sun, and
    // the engine brings the casters back.
    uint wanted;
    uint pad0;
};
static const float XRAY_R5_SUN_VIEW_SCALE = 16777216.0;

struct R5SunView
{
    // Nothing outside this part of the map is read, nor behind this depth. In clip space:
    // the smallest x and y, and the largest. If the map is not needed, none is inside.
    float4 bounds;
    float farthest;
    bool needed;
};

R5SunView r5_sun_view(StructuredBuffer<R5SunViewState> states, uint cascade)
{
    R5SunViewState state = states[cascade];
    R5SunView view;
    view.needed = states[0].seesSky != 0u && all(state.edges.xy <= -state.edges.zw);
    view.bounds = view.needed ?
        float4(state.edges.xy, -state.edges.zw) / XRAY_R5_SUN_VIEW_SCALE :
        float4(1.0, 1.0, -1.0, -1.0);
    view.farthest = view.needed ? float(-state.farthest) / XRAY_R5_SUN_VIEW_SCALE : 0.0;
    return view;
}

// VkDrawIndirectCommand.
struct R5IndirectDraw
{
    uint vertexCount;
    uint instanceCount;
    uint firstVertex;
    uint firstInstance;
};

// VkDrawIndexedIndirectCommand. The input assembly reads the indices, so vertices
// that triangles share are shaded once.
struct R5IndexedIndirectDraw
{
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int vertexOffset;
    uint firstInstance;
};

// firstInstance carries the index of a draw record to SV_InstanceID.
R5IndexedIndirectDraw r5_indexed_command(R5DrawRecord draw, uint recordIndex)
{
    R5IndexedIndirectDraw command;
    command.indexCount = draw.indexCount;
    command.instanceCount = 1u;
    command.firstIndex = draw.firstIndex;
    command.vertexOffset = draw.vertexOffset;
    command.firstInstance = recordIndex;
    return command;
}

#endif
