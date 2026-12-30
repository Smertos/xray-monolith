#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/material.hlsl"
#include "common/shadow_filter.hlsl"
#include "common/sun_maps.hlsl"
#include "common/surface.hlsl"
#include "common/tonemap.hlsl"
#include "common/view_ray.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"
#include "lighting/wet_surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_exposure StructuredBuffer<R5ExposureState> exposure;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormal Texture2D<float2> gbufferNormal;
XRAY_R5_BINDING_gbufferMaterial Texture2D<float4> gbufferMaterial;
XRAY_R5_BINDING_sceneDepth Texture2D<float> sceneDepth;
XRAY_R5_BINDING_sunShadow0 Texture2D<float> sunShadow0;
XRAY_R5_BINDING_sunShadow1 Texture2D<float> sunShadow1;
XRAY_R5_BINDING_sunShadow2 Texture2D<float> sunShadow2;
XRAY_R5_BINDING_localShadowAtlas Texture2D<float> localShadowAtlas;
XRAY_R5_BINDING_lights StructuredBuffer<R5LightRecord> lights;
XRAY_R5_BINDING_lightTiles StructuredBuffer<R5LightTile> lightTiles;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_environment0 TextureCube<float4> environment0;
XRAY_R5_BINDING_environment1 TextureCube<float4> environment1;
XRAY_R5_BINDING_materialCurves Texture3D<float4> materialCurves;
XRAY_R5_BINDING_wetDepth Texture2D<float> wetDepth;
XRAY_R5_BINDING_waterSplashes Texture2DArray<float4> waterSplashes;
XRAY_R5_BINDING_waterFlow Texture2D<float4> waterFlow;
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
// The same samplers with the type for the one that compares. The render graph knows them by
// their name.
namespace r5_compare
{
XRAY_R5_BINDING_materialSamplers SamplerComparisonState materialSamplers[16];
}

// The lit share between the four nearest texels, for a map of the sun.
float r5_sun_texels(Texture2D<float> shadowMap, float2 place, float receiverDepth)
{
    return shadowMap.SampleCmpLevelZero(
        r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW], place, receiverDepth);
}

// A search that finds less than this, or all but this, needs no filter.
static const float R5_SUN_NOTHING = 0.001;

// R4 shadow_pcss: the farther the thing that casts the shadow, the softer its edge.
// "radius" is the largest one, in whole texels. The search reads every texel that the
// filter can reach, so an edge begins and ends where the filter does. The nine single
// texels of R4 miss small things, which leaves squares in the edge.
// "coordinate" clears the surface itself for a radius of one texel. "slope" is how much
// nearer to the sun the surface can be for each texel more.
float r5_soft_sun_shadow(Texture2D<float> shadowMap, float2 size, float3 coordinate,
    float slope, int radius, uint samples)
{
    SamplerState pointClamp = materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP];
    float2 texel = 1.0 / size;
    float2 place = coordinate.xy * size - 0.5;
    float2 part = frac(place);
    // The corner between the four nearest texels.
    float2 middle = (place - part + 1.0) * texel;
    float searchDepth = coordinate.z - slope * float(radius - 1);
    // Most surfaces are all lit or all in the shadow. One comparison for each four texels
    // tells, in a tenth of the time of the search. All four count the same at their corner.
    float lit = 0.0;
    int x;
    int y;
    [branch]
    if (radius == 2)
    {
        // The two near maps with the default size and medium quality.
        [unroll]
        for (y = -2; y <= 2; y += 2)
        {
            [unroll]
            for (x = -2; x <= 2; x += 2)
                lit += r5_sun_texels(shadowMap, middle + float2(x, y) * texel, searchDepth);
        }
    }
    else
    {
        [loop]
        for (y = -radius; y <= radius; y += 2)
        {
            [loop]
            for (x = -radius; x <= radius; x += 2)
                lit += r5_sun_texels(shadowMap, middle + float2(x, y) * texel, searchDepth);
        }
    }
    float whole = float((radius + 1) * (radius + 1));
    [branch]
    if (lit < R5_SUN_NOTHING || lit > whole - R5_SUN_NOTHING)
        return lit < R5_SUN_NOTHING ? 0.0 : 1.0;

    float weights = 0.0;
    float blockerDepth = 0.0;
    // Few values live here at once: the shader just fits into the registers for 16 pixels
    // per thread on Intel Xe; see docs/profiling.md.
    [loop]
    for (y = -radius; y <= radius; y += 2)
    {
        [loop]
        for (x = -radius; x <= radius; x += 2)
        {
            // From the bottom left to the top left, against the clock.
            float4 depths = shadowMap.GatherRed(pointClamp, middle + float2(x, y) * texel);
            // The end of the search counts nothing, so no texel comes in with a jump.
            float2 wide = float(radius) + 1.0 - abs(float2(x, x + 1) - part.x);
            float2 high = float(radius) + 1.0 - abs(float2(y, y + 1) - part.y);
            float4 count = depths < searchDepth ? wide.xyyx * high.yyxx : 0.0;
            weights += dot(count, 1.0);
            blockerDepth += dot(count, depths);
        }
    }
    float all = whole * whole;
    if (weights < R5_SUN_NOTHING || weights > all - R5_SUN_NOTHING)
        return weights < R5_SUN_NOTHING ? 1.0 : 0.0;

    blockerDepth /= weights;
    float softness = saturate((coordinate.z - blockerDepth) * 150.0 / blockerDepth);
    float reach = max(float(radius) * softness * softness, 1.0);
    coordinate.z -= slope * (reach - 1.0);
    texel *= reach;
    float visibility = 0.0;
    // Each quality takes eight or more. Unrolled, their places are constants.
    uint index;
    [unroll]
    for (index = 0u; index < 8u; ++index)
    {
        visibility += r5_sun_texels(shadowMap,
            coordinate.xy + R5_POISSON_DISK[index] * texel, coordinate.z);
    }
    [loop]
    for (; index < samples; ++index)
    {
        visibility += r5_sun_texels(shadowMap,
            coordinate.xy + R5_POISSON_DISK[index] * texel, coordinate.z);
    }
    return visibility / float(samples);
}

// "place" is the surface in the clip space of the map, which has no perspective. "offset",
// in the same space, keeps a surface from shading itself. "steepness" is one over the square
// of the cosine between the normal and the sun.
float r5_sample_sun_shadow_map(Texture2D<float> shadowMap, float3 place, float3 offset,
    float steepness, float depthBias, float reach)
{
    float3 coordinate = place + offset;
    if (any(abs(coordinate.xy) >= 1.0) || coordinate.z <= 0.0 || coordinate.z >= 1.0)
        return 1.0;

    coordinate = float3(coordinate.xy * 0.5 + 0.5, coordinate.z + depthBias);
    uint filterMode = sunShadowData[0].settings.z;
    [branch]
    if (filterMode > 1u)
    {
        float2 size;
        shadowMap.GetDimensions(size.x, size.y);
        // The offset fits texels up to 1.5 away, and this filter reaches 2. Beyond that only
        // the depth changes. A longer offset would move the shadow aside.
        return r5_soft_sun_shadow(shadowMap, size,
            coordinate + offset * (float3(0.25, 0.25, 0.5) / 1.5),
            max(-offset.z, 0.0) * (steepness / 1.5), r5_soft_sun_radius(reach * size.x),
            min(filterMode, 32u));
    }
    return r5_sun_texels(shadowMap, coordinate.xy, coordinate.z);
}

float r5_sun_shadow(float3 worldPosition, float3 normal, float3 toSun)
{
    R5SunShadowData shadow = sunShadowData[0];
    float viewDistance = distance(worldPosition, frameData[0].cameraPosition.xyz);
    if ((shadow.settings.x & 7u) == 0u)
        return 1.0;
    // The whole picture shows a closed room, and the maps are empty. This also holds for
    // what lies beyond the maps.
    if (sunViews[0].seesSky == 0u)
        return 0.0;
    if (viewDistance > shadow.splitDistances.z)
        return 1.0;

    float sunCosine = dot(normal, toSun);
    float3 slopeOffset = normal * sqrt(saturate(1.0 - sunCosine * sunCosine));
    float steepness = 1.0 / max(sunCosine * sunCosine, 0.0025);
    // Five texels in the maps of R4.
    float3 reach = 5.0 / float(max(shadow.settings.w, 1u)) *
        R5_SUN_MAPS_OF_R4 * shadow.inverseExtents.xyz;
    float visibility = 0.0;
    // What the maps before leave to the next one.
    float rest = 1.0;
    float3 place = mul(shadow.viewProjection0, float4(worldPosition, 1.0)).xyz;
    float share = r5_sun_map_share(shadow, 0u, place.xy, viewDistance);
    [branch]
    if (share > 0.0)
    {
        visibility = share * r5_sample_sun_shadow_map(sunShadow0, place,
            mul((float3x3)shadow.viewProjection0, slopeOffset) * shadow.normalOffsets.x,
            steepness, shadow.depthBias.x, reach.x);
        rest = 1.0 - share;
    }
    place = mul(shadow.viewProjection1, float4(worldPosition, 1.0)).xyz;
    share = rest * r5_sun_map_share(shadow, 1u, place.xy, viewDistance);
    [branch]
    if (share > 0.0)
    {
        visibility += share * r5_sample_sun_shadow_map(sunShadow1, place,
            mul((float3x3)shadow.viewProjection1, slopeOffset) * shadow.normalOffsets.y,
            steepness, shadow.depthBias.y, reach.y);
        rest -= share;
    }
    [branch]
    if (rest > 0.0)
    {
        place = mul(shadow.viewProjection2, float4(worldPosition, 1.0)).xyz;
        visibility += rest * r5_sample_sun_shadow_map(sunShadow2, place,
            mul((float3x3)shadow.viewProjection2, slopeOffset) * shadow.normalOffsets.z,
            steepness, shadow.depthBias.z, reach.z);
    }
    return visibility;
}

struct R5LightingVertexOutput
{
    float4 position : SV_Position;
    // See r5_view_ray.
    noperspective float3 ray : TEXCOORD0;
    nointerpolation float3 raySlope : TEXCOORD1;
    nointerpolation float4 depthRows : TEXCOORD2;
    nointerpolation float2 fogOfDistance : TEXCOORD3;
    nointerpolation float3 toSun : TEXCOORD4;
};

R5LightingVertexOutput vs_lighting(uint vertex : SV_VertexID)
{
    R5FrameData frame = frameData[0];
    float2 ndc = float2(vertex == 2 ? 3.0 : -1.0, vertex == 1 ? 3.0 : -1.0);
    R5LightingVertexOutput output;
    // The depth test leaves out the sky: this is the last depth in front of it.
    output.position = float4(ndc, 0.99999994, 1.0);
    output.ray = r5_view_ray(frame, frame.inverseViewProjection, ndc);
    output.raySlope = r5_view_ray_slope(frame, frame.inverseViewProjection);
    output.depthRows = r5_depth_rows(frame);
    output.fogOfDistance = r5_fog_line(frame);
    output.toSun = -normalize(frame.sunDirection.xyz);
    return output;
}

// Light of both sky cubes from one direction. R4 squares it.
float3 r5_environment_light(R5FrameData frame, float3 direction)
{
    float3 light = frame.environmentHemi.rgb * lerp(
        environment0.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        environment1.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
        frame.environmentHemi.w);
    return light * light;
}

// R4 hmodel.h. The baked hemisphere goes through the material curves instead of
// scaling the light directly. The reflection exists only in rain.
void r5_hemisphere_light(R5FrameData frame, float3 viewDirection, float3 normal,
    float hemi, float gloss, float materialCoordinate,
    out float3 diffuse, out float3 specular)
{
    diffuse = frame.environmentAmbient.rgb;
    specular = 0.0;
    // Under a roof the table is black. Most pixels of a room are.
    [branch]
    if (hemi <= 0.0)
        return;
    float rain = frame.rainColorAndDensity.a;
    // The diffuse curve does not depend on the second cosine, which is that between the
    // reflected view and the view.
    float halfCosine = 0.5;
    [branch]
    if (rain > 0.0)
    {
        float facing = dot(viewDirection, normal);
        halfCosine = 1.0 - facing * facing;
    }
    float2 response = r5_material_response(materialCurves, materialSamplers[0],
        hemi, halfCosine, materialCoordinate);
    [branch]
    if (response.x > 0.0)
        diffuse += r5_environment_light(frame, normal) * response.x;

    [branch]
    if (rain <= 0.0)
        return;
    float strength = response.y * (gloss + rain * 0.25) * (1.0 - response.x) *
        15.0 * (rain * 2.0);
    // It scales the color of the surface, and the cubes hold at most 1.
    float3 brightest = frame.environmentHemi.rgb * frame.environmentHemi.rgb;
    [branch]
    if (strength * max(max(brightest.r, brightest.g), brightest.b) <= 0.001)
        return;

    float3 reflected = reflect(viewDirection, normal);
    reflected /= max(max(abs(reflected.x), abs(reflected.y)), abs(reflected.z));
    if (reflected.y < 0.999)
        reflected.y = reflected.y * 2.0 - 1.0;
    specular = r5_environment_light(frame, reflected) * strength;
}

// R4 lmodel.h: rgb diffuse and a specular strength of one light.
float4 r5_direct_light(float3 normal, float3 toLight, float3 toViewer,
    float materialCoordinate)
{
    return r5_material_response(materialCurves, materialSamplers[0],
        dot(toLight, normal), dot(normalize(toLight + toViewer), normal),
        materialCoordinate).xxxy;
}

// Two values in one register. The G-buffer has 16-bit floats, so nothing gets lost.
uint r5_pack_halves(float2 values) { return f32tof16(values.x) | f32tof16(values.y) << 16; }
float2 r5_unpack_halves(uint packed) { return f16tof32(uint2(packed, packed >> 16)); }

// Loads one row at a time: a whole record for each pixel of a thread takes a third of the
// registers that Intel GPUs have at 16 pixels.
float r5_shadow_clip(uint view, uint row, float3 position)
{
    return dot(localShadows[view].viewProjection[row], float4(position, 1.0));
}

// "axis" and its w are those of the record.
float r5_local_shadow(uint view, float4 axis, float3 worldPosition, float3 normal,
    float3 toLight)
{
    // Only drops on a surface that faces away from the lamp come here without a map.
    // The surface itself is in the way of the light then.
    R5ShadowViewState state = shadowViews[localShadows[view].stateIndex];
    if (state.outdated != 0u && state.needed == 0u)
        return 0.0;
    float texel = axis.w * r5_shadow_clip(view, 3u, worldPosition);
    // Depth is measured along the axis. Across a filter radius r it changes by
    // r * sin / dot(normal, ray), and a step d along the normal gains
    // d / dot(normal, ray), so d = r * sin covers every slope. The sine is that
    // of the angle between the normal and the axis. Half a texel more absorbs
    // normals that differ from the geometry.
    float cosine = dot(normal, axis.xyz);
    float3 receiver = worldPosition +
        normal * (1.5 * sqrt(2.0) * texel * sqrt(saturate(1.0 - cosine * cosine))) +
        toLight * (0.5 * texel);
    float3 clip = float3(r5_shadow_clip(view, 0u, receiver), r5_shadow_clip(view, 1u, receiver),
        r5_shadow_clip(view, 2u, receiver)) / r5_shadow_clip(view, 3u, receiver);
    float4 transform = localShadows[view].atlasTransform;
    float2 size;
    localShadowAtlas.GetDimensions(size.x, size.y);
    float2 position = ((clip.xy * transform.xy + transform.zw) * 0.5 + 0.5) * size;
    float4 tile = float4(localShadows[view].tileTexels);
    SamplerComparisonState compare = r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW];
    // R4 filters the shadows of lamps like those of the sun. R5 follows it only at
    // the lowest quality.
    [branch]
    if (sunShadowData[0].settings.z == 1u)
    {
        return r5_shadow_four_texels(
            localShadowAtlas, compare, size, position, tile.xy, tile.zw, clip.z);
    }
    return r5_shadow_nine_texels(
        localShadowAtlas, compare, size, position, tile.xy, tile.zw, clip.z);
}

// Light of a lamp in the accumulator of R4. "material" holds the bits of r5_material_bits.
float4 r5_local_light(uint lightIndex, float3 worldPosition, float3 normal,
    uint material, bool isHud)
{
    float4 place = lights[lightIndex].positionAndRange;
    float3 toLight = place.xyz - worldPosition;
    float distanceSquared = dot(toLight, toLight);
    float range = r5_light_reach(place.w);
    float rangeSquared = range * range;
    // The material table is black where the surface faces away.
    [branch]
    if (distanceSquared >= rangeSquared || rangeSquared <= 0.0001 ||
        dot(toLight, normal) <= 0.0)
        return 0.0;
    [branch]
    if (isHud)
    {
        // R4 marks the pixels of a light with the stencil, by the depth in the depth
        // buffer. The hands take the first 2% of it, which is right behind the near plane
        // of the world. So a light reaches them only if its volume holds that point of the
        // view ray. A projection stores the same depth for all points at the same distance
        // along the view.
        float4 world = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));
        float4 hand = mul(frameData[0].hudViewProjection,
            float4(worldPosition - frameData[0].cameraPosition.xyz, 1.0));
        if (!r5_in_light_volume(localShadows, lights[lightIndex], r5_unproject(
                frameData[0].inverseViewProjection, world.xy / world.w,
                hand.z / hand.w * XRAY_R5_HUD_DEPTH_SCALE)))
            return 0.0;
    }
    float inverseDistance = rsqrt(max(distanceSquared, 0.0001));
    float3 lightDirection = toLight * inverseDistance;
    float strength = saturate(1.0 - distanceSquared / rangeSquared);
    uint view = lights[lightIndex].projectionIndex;
    bool spot = lights[lightIndex].type == XRAY_R5_LIGHT_SPOT &&
        view != XRAY_R5_INVALID_INDEX;
    [branch]
    if (view != XRAY_R5_INVALID_INDEX)
    {
        view += spot ? 0u : r5_point_shadow_face(lightDirection);
        float4 axis = localShadows[view].axisAndTexel;
        [branch]
        if (spot)
        {
            // R4 draws the cone of a spot and multiplies the light, including its
            // specular strength, by a projected texture. The texture alone shapes the
            // beam.
            float axial = r5_shadow_clip(view, 3u, worldPosition);
            float cosine = -dot(lightDirection, axis.xyz);
            float coneCosine = cos(lights[lightIndex].directionAndCone.w * 0.5);
            if (axial <= 0.0 || axial > place.w || cosine < coneCosine)
                return 0.0;
            if (lights[lightIndex].projectedMaterial == XRAY_R5_INVALID_INDEX)
                strength *= smoothstep(coneCosine, min(1.0, coneCosine + 0.1), cosine);
        }
        // Before the texture and the table, while few values are needed.
        [branch]
        if (axis.w > 0.0)
        {
            // The top bit of "view" is 0. With it, the compiler cannot unpack the normal
            // before the loop and keep it all the time. The same trick is used below.
            strength *= r5_local_shadow(view, axis, worldPosition,
                r5_receiver_normal(material ^ (view >> 31)),
                lightDirection);
            [branch]
            if (strength <= 0.0)
                return 0.0;
        }
    }
    // The way to the camera, from that to the lamp: neither lives through the shadow.
    float3 toViewer = normalize(lightDirection -
        (place.xyz - frameData[0].cameraPosition.xyz) * inverseDistance);
    float4 result = strength * lights[lightIndex].colorAndSpecular * r5_direct_light(normal,
        lightDirection, toViewer, r5_material_coordinate(material ^ (lightIndex >> 31)));
    uint projected = lights[lightIndex].projectedMaterial;
    [branch]
    if (spot && projected != XRAY_R5_INVALID_INDEX)
    {
        float3 clip = float3(r5_shadow_clip(view, 0u, worldPosition),
            r5_shadow_clip(view, 1u, worldPosition), r5_shadow_clip(view, 3u, worldPosition));
        result *= materialTextures[NonUniformResourceIndex(
            r5_material(materials[projected]).baseTexture)].SampleLevel(
                materialSamplers[XRAY_R5_SAMPLER_CLAMP],
                clip.xy / clip.z * float2(0.5, -0.5) + 0.5, 0.0);
    }
    return result;
}

struct R5LightingOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    // R4's rt_Generic_1. Only cs_luminance reads it so far.
    XRAY_R5_COLOR_OUTPUT_brightColor float4 brightColor : SV_Target1;
};

// R4 lights the hands as if the projection of the world had drawn them. Its G-buffer keeps
// only the view depth. The game moves the lights that they hold in the same way
// (Device.hud_to_world).
R5LightingOutput ps_deferred(R5LightingVertexOutput input)
{
    int2 pixel = int2(input.position.xy);
    R5FrameData frame = frameData[0];
    float depth = sceneDepth.Load(int3(pixel, 0));
    bool isHud = r5_depth_domain(depth) != XRAY_R5_DRAW_DOMAIN_WORLD;
    float3 worldPosition = frame.cameraPosition.xyz +
        (input.ray + input.raySlope * (1.0 - r5_drawn_depth(depth))) *
        r5_view_depth(input.depthRows, depth);
    float3 normal = r5_decode_normal_octahedron(gbufferNormal.Load(int3(pixel, 0)));
    // What rain changes: a factor for the color, and what the gloss gains. The end needs
    // it, and the filters of the shadows need most registers, so they stay packed.
    uint wetness = r5_pack_halves(float2(1.0, 0.0));
    [branch]
    if (frame.wetSurfaces.x > 0.0)
    {
        float darkening;
        float addedGloss;
        r5_apply_wetness(frame, wetDepth, waterSplashes, waterFlow,
            materialSamplers[XRAY_R5_SAMPLER_LINEAR],
            materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP],
            r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW], worldPosition,
            ddx(worldPosition), ddy(worldPosition), gbufferAlbedo, pixel, normal, darkening,
            addedGloss);
        wetness = r5_pack_halves(float2(darkening, addedGloss));
    }
    uint material = r5_material_bits(gbufferMaterial.Load(int3(pixel, 0)));

    // R4's accumulator: rgb light and a specular strength. R4 draws selflight models over
    // it after the sun and before the local lights. Only accum_emissive.ps (16) fills the
    // specular channel.
    float emissive = r5_emissive_light(material);
    float4 light = emissive < 0.0 ? float4(frame.environmentAmbient.www, 0.0) :
        float4(emissive.xxx, emissive > 1.0 ? emissive : 0.0);
    [branch]
    if (dot(frame.sunColor.rgb, 1.0) > 0.00001 && emissive == 0.0 &&
        dot(input.toSun, normal) > 0.0)
    {
        float lit = r5_sun_shadow(worldPosition, r5_receiver_normal(material), input.toSun);
        [branch]
        if (lit > 0.0)
        {
            light = lit * frame.sunColor * r5_direct_light(normal, input.toSun,
                normalize(frame.cameraPosition.xyz - worldPosition),
                r5_material_coordinate(material));
        }
    }

    uint lightCount = r5_light_count(frame);
    bool hasTiles = r5_has_light_tiles(lightCount);
    uint tile = r5_light_tile_index(uint2(pixel) / r5_light_tile_size(frame));
    uint word = 0u;
    [loop]
    for (; word * 32u < lightCount; ++word)
    {
        // Without tiles there are few lamps, and each pixel asks them all.
        uint rest = lightCount - word * 32u;
        uint mine = rest < 32u ? (1u << rest) - 1u : ~0u;
        [branch]
        if (hasTiles)
            mine = lightTiles[tile].lights[word];
        // All pixels that run together visit the same lamp at the same time, so that its
        // record is one value for all of them.
        uint remaining = WaveActiveBitOr(mine);
        [loop]
        while (remaining != 0u)
        {
            uint bit = firstbitlow(remaining);
            remaining &= remaining - 1u;
            [branch]
            if ((mine & (1u << bit)) != 0u)
                light += r5_local_light(
                    word * 32u + bit, worldPosition, normal, material, isHud);
        }
    }

    // R4 combine_1.ps.
    float2 wet = r5_unpack_halves(wetness);
    float4 albedo = gbufferAlbedo.Load(int3(pixel, 0));
    float3 fromCamera = asfloat(asuint(worldPosition) ^ (word >> 31)) -
        frame.cameraPosition.xyz;
    float viewDistance = length(fromCamera);
    float gloss = saturate(albedo.a + wet.y);
    float3 skyDiffuse;
    float3 skySpecular;
    r5_hemisphere_light(frame, fromCamera / viewDistance, normal, r5_sky_light(material),
        gloss, r5_material_coordinate(material), skyDiffuse, skySpecular);
    float3 color = albedo.rgb * wet.x * (light.rgb + skyDiffuse);
    color += gloss * light.a * light.rgb + skySpecular * color;
    // The fog, before the tone mapping. clouds.hlsl draws the sky over it.
    float fog = saturate(viewDistance * input.fogOfDistance.x + input.fogOfDistance.y);
    color = lerp(color, frame.fogColor.rgb, fog);
    float scale = exposure[0].applied;
    R5LightingOutput output;
    output.sceneColor = float4(saturate(r5_tonemap(color, scale)), 1.0);
    output.brightColor = float4(
        saturate(max(color, 0.0) * scale / XRAY_R5_BRIGHT_RANGE), 1.0);
    return output;
}
