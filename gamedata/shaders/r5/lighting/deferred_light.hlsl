#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/material.hlsl"
#include "common/shadow_filter.hlsl"
#include "common/sun_maps.hlsl"
#include "common/surface.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"
#include "lighting/wet_surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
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
    float weights = 0.0;
    float blockerDepth = 0.0;
    // Few values live here at once: the shader just fits into the registers for 16 pixels
    // per thread on Intel Xe; see docs/profiling.md.
    [loop]
    for (int y = -radius; y <= radius; y += 2)
    {
        [loop]
        for (int x = -radius; x <= radius; x += 2)
        {
            float2 place = coordinate.xy * size - 0.5;
            float4 depths = shadowMap.GatherRed(pointClamp,
                (floor(place) + float2(x, y) + 1.0) / size);
            // 0 for a texel that does not shade the surface.
            depths *= 1.0 - step(coordinate.z - slope * float(radius - 1), depths);
            // The end of the search counts nothing, so no texel comes in with a jump.
            float2 wide = float(radius) + 1.0 - abs(float2(x, x + 1) - frac(place.x));
            float high = float(radius) + 1.0 - abs(float(y) - frac(place.y));
            weights += high * dot(sign(depths.wz), wide);
            blockerDepth += high * dot(depths.wz, wide);
            high = float(radius) + 1.0 - abs(float(y + 1) - frac(place.y));
            weights += high * dot(sign(depths.xy), wide);
            blockerDepth += high * dot(depths.xy, wide);
        }
    }
    float all = float((radius + 1) * (radius + 1));
    all *= all;
    if (weights < 0.001 || weights > all - 0.001)
        return weights < 0.001 ? 1.0 : 0.0;

    blockerDepth /= weights;
    float softness = saturate((coordinate.z - blockerDepth) * 150.0 / blockerDepth);
    float reach = max(float(radius) * softness * softness, 1.0);
    coordinate.z -= slope * (reach - 1.0);
    float visibility = 0.0;
    [loop]
    for (uint index = 0u; index < samples; ++index)
    {
        visibility += shadowMap.SampleCmpLevelZero(
            r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW],
            coordinate.xy + R5_POISSON_DISK[index] * reach / size, coordinate.z);
    }
    return visibility / float(samples);
}

// "offset" keeps a surface from shading itself.
// "steepness" is one over the square of the cosine between the normal and the sun.
float r5_sample_sun_shadow_map(Texture2D<float> shadowMap, float4x4 viewProjection,
    float3 worldPosition, float3 offset, float steepness, float depthBias, float reach)
{
    float4 clip = mul(viewProjection, float4(worldPosition + offset, 1.0));
    float3 coordinate = clip.xyz / clip.w;
    float2 uv = coordinate.xy * 0.5 + 0.5;
    if (any(uv <= 0.0) || any(uv >= 1.0) ||
        coordinate.z <= 0.0 || coordinate.z >= 1.0)
        return 1.0;

    float2 size;
    shadowMap.GetDimensions(size.x, size.y);
    float receiverDepth = coordinate.z + depthBias;
    uint filterMode = sunShadowData[0].settings.z;
    [branch]
    if (filterMode > 1u)
    {
        // The offset fits texels up to 1.5 away, and this filter reaches 2. Beyond that only
        // the depth changes. A longer offset would move the shadow aside.
        float3 clearance = mul(viewProjection, float4(offset, 0.0)).xyz / 1.5;
        return r5_soft_sun_shadow(shadowMap, size,
            float3(uv, receiverDepth) + clearance * float3(0.25, 0.25, 0.5),
            max(-clearance.z, 0.0) * steepness, r5_soft_sun_radius(reach * size.x),
            min(filterMode, 32u));
    }
    return shadowMap.SampleCmpLevelZero(
        r5_compare::materialSamplers[XRAY_R5_SAMPLER_SHADOW], uv, receiverDepth);
}

float r5_sun_shadow(float3 worldPosition, float3 normal)
{
    R5FrameData frame = frameData[0];
    R5SunShadowData shadow = sunShadowData[0];
    float viewDistance = distance(worldPosition, frame.cameraPosition.xyz);
    if ((shadow.settings.x & 7u) == 0u || viewDistance > shadow.splitDistances.z)
        return 1.0;
    // The whole picture shows a closed room, and the maps are empty.
    if (sunViews[0].seesSky == 0u)
        return 0.0;

    float sunCosine = dot(normal, -normalize(frame.sunDirection.xyz));
    float3 slopeOffset = normal * sqrt(saturate(1.0 - sunCosine * sunCosine));
    float steepness = 1.0 / max(sunCosine * sunCosine, 0.0025);
    // Five texels in the maps of R4.
    float3 reach = 5.0 / float(max(shadow.settings.w, 1u)) *
        R5_SUN_MAPS_OF_R4 * shadow.inverseExtents.xyz;
    float visibility = 0.0;
    // What the maps before leave to the next one.
    float rest = 1.0;
    float share = r5_sun_map_share(shadow, 0u,
        mul(shadow.viewProjection0, float4(worldPosition, 1.0)).xy, viewDistance);
    [branch]
    if (share > 0.0)
    {
        visibility = share * r5_sample_sun_shadow_map(sunShadow0,
            shadow.viewProjection0, worldPosition,
            slopeOffset * shadow.normalOffsets.x, steepness,
            shadow.depthBias.x, reach.x);
        rest = 1.0 - share;
    }
    share = rest * r5_sun_map_share(shadow, 1u,
        mul(shadow.viewProjection1, float4(worldPosition, 1.0)).xy, viewDistance);
    [branch]
    if (share > 0.0)
    {
        visibility += share * r5_sample_sun_shadow_map(sunShadow1,
            shadow.viewProjection1, worldPosition,
            slopeOffset * shadow.normalOffsets.y, steepness,
            shadow.depthBias.y, reach.y);
        rest -= share;
    }
    [branch]
    if (rest > 0.0)
    {
        visibility += rest * r5_sample_sun_shadow_map(sunShadow2,
            shadow.viewProjection2, worldPosition,
            slopeOffset * shadow.normalOffsets.z, steepness,
            shadow.depthBias.z, reach.z);
    }
    return visibility;
}

struct R5FullscreenOutput
{
    float4 position : SV_Position;
};

R5FullscreenOutput vs_fullscreen(uint vertex : SV_VertexID)
{
    R5FullscreenOutput output;
    output.position = float4(vertex == 2 ? 3.0 : -1.0,
        vertex == 1 ? 3.0 : -1.0, 0.0, 1.0);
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
    float3 reflected = reflect(viewDirection, normal);
    float2 response = r5_material_response(materialCurves, materialSamplers[0],
        hemi, 0.5 + 0.5 * dot(reflected, viewDirection), materialCoordinate);
    // Under a roof the table is black.
    diffuse = frame.environmentAmbient.rgb;
    [branch]
    if (response.x > 0.0)
        diffuse += r5_environment_light(frame, normal) * response.x;

    float rain = frame.rainColorAndDensity.a;
    float strength = response.y * (gloss + rain * 0.25) * (1.0 - response.x) *
        15.0 * (rain * 2.0);
    // It scales the color of the surface, and the cubes hold at most 1.
    float3 brightest = frame.environmentHemi.rgb * frame.environmentHemi.rgb;
    specular = 0.0;
    [branch]
    if (strength * max(max(brightest.r, brightest.g), brightest.b) <= 0.001)
        return;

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

// Light of a lamp in the accumulator of R4. "surface" and "receiver" are packed: the
// material coordinate, and the normal that the shadow uses.
float4 r5_local_light(uint lightIndex, float3 worldPosition, float3 normal,
    uint surface, uint receiver, bool isHud)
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
                r5_receiver_normal(receiver ^ (view >> 31)),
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
        lightDirection, toViewer, r5_unpack_halves(surface ^ (lightIndex >> 31)).x);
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
};

R5LightingOutput ps_deferred(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    R5FrameData frame = frameData[0];
    float depth = sceneDepth.Load(int3(pixel, 0));
    float2 uv = input.position.xy * frame.resolutionAndInvResolution.zw;
    float2 ndc = uv * 2.0 - 1.0;
    uint domain = r5_depth_domain(depth);
    float3 worldPosition = r5_lit_position(frame, domain, ndc, depth);
    bool isHud = domain != XRAY_R5_DRAW_DOMAIN_WORLD;
    // Pixels of the sky leave now, and neighbors need them for this.
    float3 worldDx = ddx(worldPosition);
    float3 worldDy = ddy(worldPosition);
    if (r5_is_sky(depth))
    {
        // The sky covers this pixel.
        R5LightingOutput sky;
        sky.sceneColor = float4(0.0, 0.0, 0.0, 1.0);
        return sky;
    }
    float3 normal = r5_decode_normal_octahedron(gbufferNormal.Load(int3(pixel, 0)));
    float darkening = 1.0;
    float addedGloss = 0.0;
    [branch]
    if (frame.wetSurfaces.x > 0.0)
    {
        r5_apply_wetness(frame, wetDepth, waterSplashes, waterFlow, materialSamplers[0],
            materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], worldPosition, worldDx, worldDy,
            gbufferAlbedo, pixel, normal, darkening, addedGloss);
    }
    float4 material = gbufferMaterial.Load(int3(pixel, 0));
    // The lamps need most registers, so what the end needs goes through them packed.
    float materialCoordinate = r5_material_coordinate(material);
    uint surface = r5_pack_halves(float2(materialCoordinate, darkening));
    uint receiver = r5_receiver_bits(material);
    float4 stored = gbufferAlbedo.Load(int3(pixel, 0));
    uint3 albedoBytes = uint3(stored.rgb * 255.0 + 0.5);
    uint packedAlbedo = albedoBytes.r | albedoBytes.g << 8 | albedoBytes.b << 16;
    uint glossAndHemi = r5_pack_halves(
        float2(saturate(stored.a + addedGloss), material.b));

    // R4's accumulator: rgb light and a specular strength.
    float4 light = 0.0;
    float3 toSun = -normalize(frame.sunDirection.xyz);
    [branch]
    if (dot(frame.sunColor.rgb, 1.0) > 0.00001 && dot(toSun, normal) > 0.0)
    {
        light = frame.sunColor * r5_direct_light(normal, toSun,
            normalize(frame.cameraPosition.xyz - worldPosition), materialCoordinate) *
            r5_sun_shadow(worldPosition, r5_receiver_normal(receiver));
    }
    // R4 draws selflight models over the accumulator after the sun and before
    // the local lights. Only accum_emissive.ps (16) fills the specular channel.
    float emissive = r5_emissive_light(material);
    if (emissive > 0.0)
        light = float4(emissive.xxx, emissive > 1.0 ? emissive : 0.0);
    else if (emissive < 0.0)
        light = float4(frame.environmentAmbient.www, 0.0);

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
                light += r5_local_light(word * 32u + bit, worldPosition, normal, surface,
                    receiver, isHud);
        }
    }

    // R4 combine_1.ps.
    float3 albedo = float3(packedAlbedo & 255u, (packedAlbedo >> 8) & 255u,
        packedAlbedo >> 16) / 255.0 * r5_unpack_halves(surface).y;
    float3 fromCamera = asfloat(asuint(worldPosition) ^ (word >> 31)) -
        frame.cameraPosition.xyz;
    float gloss = r5_unpack_halves(glossAndHemi).x;
    float3 skyDiffuse;
    float3 skySpecular;
    r5_hemisphere_light(frame, normalize(fromCamera), normal,
        r5_unpack_halves(glossAndHemi).y, gloss, r5_unpack_halves(surface).x, skyDiffuse,
        skySpecular);
    float3 color = albedo * (light.rgb + skyDiffuse);
    R5LightingOutput output;
    output.sceneColor = float4(color + gloss * light.a * light.rgb +
        skySpecular * color, 1.0);
    return output;
}
