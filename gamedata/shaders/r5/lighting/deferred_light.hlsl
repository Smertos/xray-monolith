#include "common/abi_types.hlsl"
#include "common/fog.hlsl"
#include "common/material.hlsl"
#include "common/shadow_filter.hlsl"
#include "common/surface.hlsl"
#include "lighting/light_tiles.hlsl"
#include "lighting/shadow_view.hlsl"
#include "lighting/wet_surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_gbufferAlbedo Texture2D<float4> gbufferAlbedo;
XRAY_R5_BINDING_gbufferNormalGloss Texture2D<float4> gbufferNormalGloss;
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

// R4 shadow_pcss: the farther the thing that casts the shadow, the softer its edge.
// "reach" is the largest radius in the map, five texels of R4.
float r5_soft_sun_shadow(Texture2D<float> shadowMap, float2 size, float3 coordinate,
    float3 clearance, float reach, uint samples)
{
    int2 center = int2(coordinate.xy * size);
    int2 spacing = max(int2(reach * size + 0.5), 1);
    float blockers = 0.0;
    float blockerDepth = 0.0;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float depth = shadowMap.Load(int3(
                clamp(center + int2(x, y) * spacing, 0, int2(size) - 1), 0));
            if (depth < coordinate.z - 0.0001)
            {
                blockers += 1.0;
                blockerDepth += depth;
            }
        }
    }
    if (blockers == 0.0 || blockers == 9.0)
        return blockers == 0.0 ? 1.0 : 0.0;

    blockerDepth /= blockers;
    float softness = saturate((coordinate.z - blockerDepth) * 150.0 / blockerDepth);
    float2 radius = max(1.0 / size, reach * softness * softness);
    // The clearance fits a radius of 1.5 texels.
    coordinate += clearance * max((radius.x * size.x + 1.0) / 1.5 - 1.0, 0.0);
    float visibility = 0.0;
    [loop]
    for (uint index = 0u; index < samples; ++index)
    {
        visibility += r5_shadow_gather(shadowMap,
            materialSamplers[XRAY_R5_SAMPLER_POINT_CLAMP], size,
            coordinate.xy + R5_POISSON_DISK[index] * radius, coordinate.z);
    }
    return visibility / float(samples);
}

// "offset" keeps a surface from shading itself.
float r5_sample_sun_shadow_map(Texture2D<float> shadowMap, float4x4 viewProjection,
    float3 worldPosition, float3 offset, float depthBias, float reach)
{
    float4 clip = mul(viewProjection, float4(worldPosition + offset, 1.0));
    float3 coordinate = clip.xyz / clip.w;
    float2 uv = coordinate.xy * 0.5 + 0.5;
    if (any(uv <= 0.0) || any(uv >= 1.0) ||
        coordinate.z <= 0.0 || coordinate.z >= 1.0)
        return 1.0;

    float2 size;
    shadowMap.GetDimensions(size.x, size.y);
    int2 last = int2(size) - 1;
    float receiverDepth = coordinate.z + depthBias;
    uint filterMode = sunShadowData[0].settings.z;
    [branch]
    if (filterMode > 1u)
    {
        float3 clearance = mul(viewProjection, float4(offset, 0.0)).xyz;
        clearance.xy *= 0.5;
        return r5_soft_sun_shadow(shadowMap, size, float3(uv, receiverDepth), clearance,
            reach, min(filterMode, 32u));
    }
    if (filterMode == 1u)
        return r5_shadow_four_texels(shadowMap, uv * size, 0, last, receiverDepth);
    return r5_shadow_nine_texels(shadowMap, int2(uv * size), 0, last, receiverDepth);
}

float r5_sun_shadow(float3 worldPosition, float3 normal)
{
    R5FrameData frame = frameData[0];
    R5SunShadowData shadow = sunShadowData[0];
    if ((shadow.settings.x & 7u) == 0u)
        return 1.0;
    float viewDistance = distance(worldPosition, frame.cameraPosition.xyz);
    uint cascade = viewDistance <= shadow.splitDistances.x ? 0u :
        (viewDistance <= shadow.splitDistances.y ? 1u : 2u);
    if (viewDistance > shadow.splitDistances.z ||
        (shadow.settings.x & (1u << cascade)) == 0u)
        return 1.0;

    float sunCosine = dot(normal, -normalize(frame.sunDirection.xyz));
    float3 slopeOffset = normal * sqrt(saturate(1.0 - sunCosine * sunCosine));
    // Five texels in the maps of R4, which are 20, 40, and 160 m wide. The cascades
    // of R5 end at the same distances, but their maps are wider.
    float3 reach = 5.0 / float(max(shadow.settings.w, 1u)) *
        shadow.splitDistances.xyz * shadow.inverseExtents.xyz;
    float visibility;
    if (cascade == 0u)
        visibility = r5_sample_sun_shadow_map(sunShadow0,
            shadow.viewProjection0, worldPosition,
            slopeOffset * shadow.normalOffsets.x, shadow.depthBias.x, reach.x);
    else if (cascade == 1u)
        visibility = r5_sample_sun_shadow_map(sunShadow1,
            shadow.viewProjection1, worldPosition,
            slopeOffset * shadow.normalOffsets.y, shadow.depthBias.y, reach.y);
    else
        visibility = r5_sample_sun_shadow_map(sunShadow2,
            shadow.viewProjection2, worldPosition,
            slopeOffset * shadow.normalOffsets.z, shadow.depthBias.z, reach.z);

    if (cascade >= 2u)
        return visibility;
    float split = cascade == 0u ? shadow.splitDistances.x :
        shadow.splitDistances.y;
    float transition = cascade == 0u ?
        shadow.transitionWidths.x : shadow.transitionWidths.y;
    float blend = saturate((viewDistance - (split - transition)) /
        max(transition, 0.0001));
    if (blend <= 0.0)
        return visibility;
    float nextVisibility = cascade == 0u ?
        r5_sample_sun_shadow_map(sunShadow1,
            shadow.viewProjection1, worldPosition,
            slopeOffset * shadow.normalOffsets.y, shadow.depthBias.y, reach.y) :
        r5_sample_sun_shadow_map(sunShadow2,
            shadow.viewProjection2, worldPosition,
            slopeOffset * shadow.normalOffsets.z, shadow.depthBias.z, reach.z);
    return lerp(visibility, nextVisibility, blend);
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
    diffuse = r5_environment_light(frame, normal) * response.x +
        frame.environmentAmbient.rgb;

    reflected /= max(max(abs(reflected.x), abs(reflected.y)), abs(reflected.z));
    if (reflected.y < 0.999)
        reflected.y = reflected.y * 2.0 - 1.0;
    float rain = frame.rainColorAndDensity.a;
    specular = r5_environment_light(frame, reflected) * response.y *
        (gloss + rain * 0.25) * (1.0 - response.x) * 15.0 * (rain * 2.0);
}

// R4 lmodel.h: rgb diffuse and a specular strength of one light.
float4 r5_direct_light(float3 normal, float3 toLight, float3 toViewer,
    float materialCoordinate)
{
    return r5_material_response(materialCurves, materialSamplers[0],
        dot(toLight, normal), dot(normalize(toLight + toViewer), normal),
        materialCoordinate).xxxy;
}

float r5_local_shadow(R5LocalShadowRecord shadow, float3 worldPosition,
    float axialDistance, float3 normal, float3 toLight)
{
    // Only drops on a surface that faces away from the lamp come here without a map.
    // The surface itself is in the way of the light then.
    R5ShadowViewState state = shadowViews[shadow.stateIndex];
    if (state.outdated != 0u && state.needed == 0u)
        return 0.0;
    float texel = shadow.axisAndTexel.w * axialDistance;
    // Depth is measured along the axis. Across a filter radius r it changes by
    // r * sin / dot(normal, ray), and a step d along the normal gains
    // d / dot(normal, ray), so d = r * sin covers every slope. The sine is that
    // of the angle between the normal and the axis. Half a texel more absorbs
    // normals that differ from the geometry.
    float cosine = dot(normal, shadow.axisAndTexel.xyz);
    float3 receiver = worldPosition +
        normal * (1.5 * sqrt(2.0) * texel * sqrt(saturate(1.0 - cosine * cosine))) +
        toLight * (0.5 * texel);
    float4 clip = mul(shadow.viewProjection, float4(receiver, 1.0));
    float2 atlas = clip.xy / clip.w * shadow.atlasTransform.xy +
        shadow.atlasTransform.zw;
    uint width;
    uint height;
    localShadowAtlas.GetDimensions(width, height);
    float2 position = (atlas * 0.5 + 0.5) * float2(width, height);
    int2 first = int2(shadow.tileTexels.xy);
    int2 last = int2(shadow.tileTexels.zw);
    float receiverDepth = clip.z / clip.w;
    // R4 filters the shadows of lamps like those of the sun. R5 follows it only at
    // the lowest quality.
    return sunShadowData[0].settings.z == 1u ?
        r5_shadow_four_texels(localShadowAtlas, position, first, last, receiverDepth) :
        r5_shadow_nine_texels(localShadowAtlas, int2(position), first, last, receiverDepth);
}

// R4 draws the cone of a spot and multiplies the light, including its specular
// strength, by a projected texture. The texture alone shapes the beam.
float4 r5_spot_light(R5LightRecord light, float3 worldPosition, float3 normal,
    float3 toLight)
{
    R5LocalShadowRecord projection = localShadows[light.projectionIndex];
    float4 clip = mul(projection.viewProjection, float4(worldPosition, 1.0));
    if (!r5_in_spot(light, projection, worldPosition, toLight))
        return 0.0;
    float coneCosine = r5_spot_cosine(light);
    float cosine = -dot(toLight, projection.axisAndTexel.xyz);
    float4 beam;
    if (light.projectedMaterial != XRAY_R5_INVALID_INDEX)
    {
        uint textureIndex = NonUniformResourceIndex(
            materials[light.projectedMaterial].baseTexture);
        beam = materialTextures[textureIndex].SampleLevel(
            materialSamplers[XRAY_R5_SAMPLER_CLAMP],
            clip.xy / clip.w * float2(0.5, -0.5) + 0.5, 0.0);
    }
    else
        beam = smoothstep(coneCosine, min(1.0, coneCosine + 0.1), cosine);
    if (projection.axisAndTexel.w > 0.0)
        beam *= r5_local_shadow(
            projection, worldPosition, clip.w, normal, toLight);
    return beam;
}

float r5_point_shadow(R5LightRecord light, float3 worldPosition, float3 normal,
    float3 toLight)
{
    R5LocalShadowRecord shadow =
        localShadows[light.projectionIndex + r5_point_shadow_face(toLight)];
    if (shadow.axisAndTexel.w <= 0.0)
        return 1.0;
    float axialDistance =
        mul(shadow.viewProjection, float4(worldPosition, 1.0)).w;
    return r5_local_shadow(shadow, worldPosition, axialDistance, normal, toLight);
}

// Light of a lamp in the accumulator of R4.
float4 r5_local_light(R5LightRecord source, float3 worldPosition, float3 normal,
    float3 receiverNormal, float3 toViewer, float materialCoordinate)
{
    float3 toLight = source.positionAndRange.xyz - worldPosition;
    float distanceSquared = dot(toLight, toLight);
    float range = r5_light_reach(source);
    float rangeSquared = range * range;
    if (distanceSquared >= rangeSquared || rangeSquared <= 0.0001)
        return 0.0;
    float3 lightDirection = toLight * rsqrt(max(distanceSquared, 0.0001));
    float4 beam = saturate(1.0 - distanceSquared / rangeSquared);
    if (source.projectionIndex != XRAY_R5_INVALID_INDEX)
    {
        if (source.type == XRAY_R5_LIGHT_SPOT)
            beam *= r5_spot_light(source, worldPosition, receiverNormal, lightDirection);
        else
            beam *= r5_point_shadow(source, worldPosition, receiverNormal, lightDirection);
    }
    return source.colorAndSpecular * r5_direct_light(normal,
        lightDirection, toViewer, materialCoordinate) * beam;
}

struct R5LightingOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5LightingOutput ps_deferred(R5FullscreenOutput input)
{
    int2 pixel = int2(input.position.xy);
    float4 albedo = gbufferAlbedo.Load(int3(pixel, 0));
    float4 normalGloss = gbufferNormalGloss.Load(int3(pixel, 0));
    float4 material = gbufferMaterial.Load(int3(pixel, 0));
    float3 normal = r5_decode_normal_octahedron(normalGloss.xy);
    float gloss = normalGloss.z;
    float materialCoordinate = material.x;
    R5FrameData frame = frameData[0];
    float depth = sceneDepth.Load(int3(pixel, 0));
    float2 uv = input.position.xy * frame.resolutionAndInvResolution.zw;
    float2 ndc = uv * 2.0 - 1.0;
    uint domain = r5_decode_draw_domain(albedo.a);
    float3 worldPosition = r5_lit_position(frame, domain, ndc, depth);
    // R4 marks the pixels of a light with the stencil, by the depth in the depth buffer.
    // The hands take the first 2% of it, which is right behind the near plane of the
    // world. So a light reaches them only if its volume holds that point of the view
    // ray.
    bool isHud = domain != XRAY_R5_DRAW_DOMAIN_WORLD;
    float3 volumePosition = r5_unproject(frame.inverseViewProjection, ndc, depth);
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
    [branch]
    if (frame.wetSurfaces.x > 0.0)
    {
        r5_apply_wetness(frame, wetDepth, waterSplashes, waterFlow, materialSamplers[0],
            worldPosition, worldDx, worldDy, albedo.rgb, normal, gloss);
    }
    float3 toViewer = normalize(frame.cameraPosition.xyz - worldPosition);
    float3 receiverNormal = r5_decode_normal_octahedron(material.zw);

    // R4's accumulator: rgb light and a specular strength.
    float4 light = frame.sunColor * r5_direct_light(normal,
        -normalize(frame.sunDirection.xyz), toViewer, materialCoordinate) *
        r5_sun_shadow(worldPosition, receiverNormal);
    // R4 draws selflight models over the accumulator after the sun and before
    // the local lights. Only accum_emissive.ps (16) fills the specular channel.
    if (material.y > 0.0)
        light = float4(material.yyy, material.y > 1.0 ? material.y : 0.0);
    else if (material.y < 0.0)
        light = float4(frame.environmentAmbient.www, 0.0);

    uint lightCount = r5_light_count(frame);
    [branch]
    if (!r5_has_light_tiles(lightCount))
    {
        [loop]
        for (uint lightIndex = 0u; lightIndex < lightCount; ++lightIndex)
        {
            R5LightRecord source = lights[lightIndex];
            if (!isHud || r5_in_light_volume(localShadows, source, volumePosition))
                light += r5_local_light(source, worldPosition, normal,
                    receiverNormal, toViewer, materialCoordinate);
        }
    }
    else
    {
        uint tile = r5_light_tile_index(uint2(pixel) / r5_light_tile_size(frame));
        [loop]
        for (uint word = 0u; word * 32u < lightCount; ++word)
        {
            uint remaining = lightTiles[tile].lights[word];
            [loop]
            while (remaining != 0u)
            {
                R5LightRecord source = lights[word * 32u + firstbitlow(remaining)];
                if (!isHud || r5_in_light_volume(localShadows, source, volumePosition))
                    light += r5_local_light(source, worldPosition, normal,
                        receiverNormal, toViewer, materialCoordinate);
                remaining &= remaining - 1u;
            }
        }
    }

    // R4 combine_1.ps.
    float3 skyDiffuse;
    float3 skySpecular;
    r5_hemisphere_light(frame, -toViewer, normal, normalGloss.w, gloss,
        materialCoordinate, skyDiffuse, skySpecular);
    float3 color = albedo.rgb * (light.rgb + skyDiffuse);
    R5LightingOutput output;
    output.sceneColor = float4(color + gloss * light.a * light.rgb +
        skySpecular * color, 1.0);
    return output;
}
