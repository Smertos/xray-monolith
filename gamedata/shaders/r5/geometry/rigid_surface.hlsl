#include "common/abi_types.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
#ifdef XRAY_R5_BINDING_sunShadowData
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
XRAY_R5_BINDING_sunViews StructuredBuffer<R5SunViewState> sunViews;
#endif
#ifdef XRAY_R5_BINDING_localShadows
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
#endif
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
#ifdef XRAY_R5_BINDING_dynamicGeometries
XRAY_R5_BINDING_dynamicGeometries StructuredBuffer<R5GeometryRecord> dynamicGeometries;
#endif
#ifdef XRAY_R5_BINDING_instances
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
#endif
#ifdef XRAY_R5_BINDING_draws
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
#endif
#ifdef XRAY_R5_BINDING_grassBlades
XRAY_R5_BINDING_grassBlades StructuredBuffer<R5GrassBlade> grassBlades;
XRAY_R5_BINDING_grassBatches StructuredBuffer<R5GrassBatch> grassBatches;
#endif
#ifdef XRAY_R5_BINDING_dynamicVertexData
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;
#endif
#ifdef XRAY_R5_BINDING_materials
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
#endif
#ifdef XRAY_R5_BINDING_materialTextures
// Pixels of one thread can belong to draws with different materials. NonUniformResourceIndex
// must be directly inside the brackets: DXC forgets it on the way through a variable.
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
#endif
#ifdef XRAY_R5_BINDING_materialSamplers
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#endif

struct R5RigidVertexOutput
{
    // Invariant, because near solids and near leaves are drawn twice, and the second pass
    // compares its depth with that of the first.
    // DXC ignores "precise" here.
    [[vk::ext_decorate(18)]] float4 position : SV_Position;
    float3 worldPosition : TEXCOORD0;
    float3 worldNormal : TEXCOORD1;
    float2 uv0 : TEXCOORD2;
    nointerpolation uint materialIndex : TEXCOORD3;
    float hemi : TEXCOORD4;
    float2 lodUv1 : TEXCOORD5;
    float3 lodParameters : TEXCOORD6;
    nointerpolation uint familyIndex : TEXCOORD7;
    nointerpolation uint drawFlags : TEXCOORD8;
    float3 worldTangent : TEXCOORD9;
    float3 worldBinormal : TEXCOORD10;
};

float r5_tree_cyclic(float phase)
{
    const float squareRootTwo = 1.4142136;
    float cycle = 2.8284271 * frac(phase) - squareRootTwo;
    return cycle * cycle - 1.0;
}

// R4 deffer_detail_w_flat.vs moves the tips with the wind.
float3 r5_grass_position(float3 worldPosition, float baseHeight, float rigidity,
    float4 wind, float4 wave)
{
    float cyclic = r5_tree_cyclic(wave.w + dot(worldPosition, wave.xyz));
    worldPosition.xz += wind.xz * ((worldPosition.y - baseHeight) * cyclic * rigidity);
    return worldPosition;
}

// R4 deffer_detail_*_flat.vs leans the normal toward the model-space vertex,
// without the rotation of the instance.
float3 r5_grass_normal(float3 fromBase, float3 localPosition)
{
    fromBase.y += 0.75;
    return lerp(normalize(fromBase), localPosition, 0.25);
}

#ifdef XRAY_R5_BINDING_grassBlades
R5RigidVertexOutput vs_grass(uint vertexIndex : SV_VertexID, uint bladeIndex : SV_InstanceID)
{
    R5GrassBlade blade = grassBlades[bladeIndex];
    R5GrassBatch batch = grassBatches[blade.hemiAndBatch >> 8];
    R5GeometryRecord geometry = geometries[batch.geometryIndex];
    float3 localPosition = r5_pull_physical_position(geometry, vertexIndex);

    int3 low = asint(blade.axes << 16) >> 16;
    int3 high = asint(blade.axes) >> 16;
    float3 axisX = float3(low.x, high.x, low.y) / 32767.0;
    float3 axisY = float3(high.y, low.z, high.z) / 32767.0;
    float3 worldPosition = blade.position + blade.scale * (localPosition.x * axisX +
        localPosition.y * axisY + localPosition.z * cross(axisX, axisY));
    worldPosition = r5_grass_position(worldPosition, blade.position.y,
        r5_pull_physical_vegetation_rigidity(geometry, vertexIndex), batch.wind, batch.wave);

    R5RigidVertexOutput output = (R5RigidVertexOutput)0;
    output.position = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));
    output.worldPosition = worldPosition;
    output.worldNormal = r5_grass_normal(worldPosition - blade.position, localPosition);
    output.uv0 = r5_pull_physical_uv0(geometry, vertexIndex);
    output.materialIndex = batch.materialIndex;
    output.hemi = float(blade.hemiAndBatch & 255u) / 255.0;
    output.lodParameters = float3(0.0, 1.0, 1.0);
    output.familyIndex = XRAY_R5_FAMILY_DETAIL;
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_dynamicGeometries
R5RigidVertexOutput r5_rigid_vertex(uint vertexIndex, R5DrawRecord draw)
{
    bool dynamicGeometry =
        (draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) != 0u;
    bool vegetation = draw.familyIndex == XRAY_R5_FAMILY_TREE;
    bool lod = draw.familyIndex == XRAY_R5_FAMILY_LOD;
    bool detail = draw.familyIndex == XRAY_R5_FAMILY_DETAIL;
    R5GeometryRecord geometry;
    float3 localPosition;
    float3 localNormal;
    uint2 localTangents;
    float2 uv0;
    float hemi;
    float rigidity = 0.0;
    float2 lodUv1 = 0.0;
    float3 lodParameters = float3(0.0, 1.0, 1.0);
    // Do not express these as conditional operators. DXC lowers them to
    // OpSelect and eagerly evaluates both address spaces, which makes a static
    // draw read the dynamic descriptor buffers (and vice versa).
    [branch]
    if (dynamicGeometry)
    {
        geometry = dynamicGeometries[draw.geometryIndex];
        localPosition = r5_pull_position(
            dynamicVertexData, geometry, vertexIndex);
        localNormal = r5_pull_normal(
            dynamicVertexData, geometry, vertexIndex);
        localTangents = r5_pull_tangents(
            dynamicVertexData, geometry, vertexIndex);
        uv0 = r5_pull_uv0(dynamicVertexData, geometry, vertexIndex);
        hemi = r5_pull_hemi(dynamicVertexData, geometry, vertexIndex);
        if (vegetation || detail)
            rigidity = r5_pull_vegetation_rigidity(
                dynamicVertexData, geometry, vertexIndex);
        lodUv1 = r5_pull_lod_uv1(
            dynamicVertexData, geometry, vertexIndex);
        if (lod)
        {
            lodParameters = r5_pull_lod_parameters(
                dynamicVertexData, geometry, vertexIndex);
        }
    }
    else
    {
        geometry = geometries[draw.geometryIndex];
        localPosition = r5_pull_physical_position(geometry, vertexIndex);
        localNormal = r5_pull_physical_normal(geometry, vertexIndex);
        localTangents = r5_pull_physical_tangents(geometry, vertexIndex);
        uv0 = r5_pull_physical_uv0(geometry, vertexIndex);
        hemi = r5_pull_physical_hemi(geometry, vertexIndex);
        if (vegetation || detail)
            rigidity = r5_pull_physical_vegetation_rigidity(
                geometry, vertexIndex);
        lodUv1 = r5_pull_physical_lod_uv1(geometry, vertexIndex);
        if (lod)
        {
            lodParameters = r5_pull_physical_lod_parameters(
                geometry, vertexIndex);
        }
    }
    float3 localTangent = r5_unpack_direction(localTangents.x);
    float3 localBinormal = r5_unpack_direction(localTangents.y);
    R5InstanceRecord instance = instances[draw.instanceIndex];
    float3 worldPosition = r5_transform_position(instance, localPosition);
    if (vegetation && (draw.flags & XRAY_R5_DRAW_TREE_STATIC) == 0u)
    {
        float cyclic = r5_tree_cyclic(frameData[0].vegetationWave.w +
            dot(worldPosition, frameData[0].vegetationWave.xyz));
        float height = worldPosition.y - instance.worldRow1.w;
        float2 displacement = frameData[0].windDirectionAndStrength.xz *
            (height * cyclic * rigidity);
        worldPosition.xz += displacement;
        // R4 deffer_tree_bump.vs. Static trees keep the axes of the vertex.
        localNormal = normalize(localPosition);
        localBinormal = abs(localNormal.z) > 0.99 ?
            float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
        localTangent = normalize(cross(localNormal, localBinormal));
        localBinormal = normalize(cross(localNormal, localTangent));
    }
    if (detail)
    {
        worldPosition = r5_grass_position(worldPosition, instance.worldRow1.w, rigidity,
            instance.vegetationColorScale, instance.vegetationColorBias);
    }

    R5RigidVertexOutput output;
    output.position = r5_apply_draw_depth_range(
        r5_draw_clip_position(frameData[0], draw.flags, worldPosition), draw.flags);
    output.worldPosition = worldPosition;
    if (detail)
    {
        output.worldNormal = r5_grass_normal(worldPosition - float3(instance.worldRow0.w,
            instance.worldRow1.w, instance.worldRow2.w), localPosition);
    }
    else
        output.worldNormal = r5_transform_direction(instance, localNormal);
    output.worldTangent = r5_transform_direction(instance, localTangent);
    output.worldBinormal = r5_transform_direction(instance, localBinormal);
    output.uv0 = uv0;
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.hemi = hemi;
    output.lodUv1 = lodUv1;
    output.lodParameters = float3(0.0, 1.0, 1.0);
    output.familyIndex = draw.familyIndex;
    output.drawFlags = draw.flags;
    if (lod)
    {
        output.lodParameters = lodParameters;
    }
    if (vegetation)
    {
        output.hemi = output.hemi * instance.vegetationColorScale.w +
            instance.vegetationColorBias.w;
    }
    if (detail)
        output.hemi = instance.vegetationColorScale.w;
    if ((draw.flags & XRAY_R5_DRAW_OBJECT_LIGHT) != 0u)
        output.hemi = r5_object_hemi(instance, output.worldNormal);
    return output;
}

R5RigidVertexOutput vs_rigid(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_rigid_vertex(vertexIndex, draws[visibleDrawIndex]);
}

struct R5DepthVertexOutput
{
    // Must be the position of vs_rigid in every bit; see R5RigidVertexOutput.
    [[vk::ext_decorate(18)]] float4 position : SV_Position;
};

// The same draw for a pass without a pixel shader.
R5DepthVertexOutput vs_solid_depth(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5DepthVertexOutput output;
    output.position = vs_rigid(vertexIndex, visibleDrawIndex).position;
    return output;
}

#ifdef XRAY_R5_BINDING_materials
typedef R5RigidVertexOutput R5CasterVertexOutput;
#else
// Opaque casters have no pixel shader. A driver removes only outputs that it can
// compare with the inputs of one, and what they need is most of the work.
struct R5CasterVertexOutput
{
    float4 position : SV_Position;
};
#endif

R5CasterVertexOutput r5_caster_vertex(R5RigidVertexOutput surface, float4 position)
{
    R5CasterVertexOutput output;
#ifdef XRAY_R5_BINDING_materials
    output = surface;
#endif
    output.position = position;
    return output;
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_materialTextures)
R5RigidVertexOutput r5_occlusion_vertex(uint vertexIndex,
    uint visibleDrawIndex, float4x4 viewProjection)
{
    // The maps stay for many frames, so the trees in them do not sway.
    R5DrawRecord draw = draws[visibleDrawIndex];
    draw.flags |= XRAY_R5_DRAW_TREE_STATIC;
    R5RigidVertexOutput output = r5_rigid_vertex(vertexIndex, draw);
    output.position = mul(viewProjection, float4(output.worldPosition, 1.0));
    return output;
}

// Seen along the falling drops.
R5RigidVertexOutput vs_rain_occlusion(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(vertexIndex, visibleDrawIndex,
        frameData[0].rainViewProjection);
}

// Seen from straight above.
R5RigidVertexOutput vs_wet_occlusion(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(vertexIndex, visibleDrawIndex,
        frameData[0].wetViewProjection);
}

// Only decides which pixels exist. ps_near_leaf must do the same for such a draw.
void ps_cutout_depth(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    float alpha = materialTextures[NonUniformResourceIndex(material.baseTexture)].Sample(
        materialSamplers[0], input.uv0).a;
    clip(alpha - material.alphaReference);
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_sunShadowData)
struct R5SunShadowVertexOutput
{
    R5CasterVertexOutput surface;
    // Drops the triangles beside what the frame reads; leaves there would cost the most.
    // Clipping would also cut the others, but that changes their depths a little.
    float4 sides : SV_CullDistance0;
};

R5SunShadowVertexOutput r5_sun_shadow_vertex(uint vertexIndex,
    uint visibleDrawIndex, uint cascade, float4x4 viewProjection)
{
    R5RigidVertexOutput surface = vs_rigid(vertexIndex, visibleDrawIndex);
    float4 clip = mul(viewProjection, float4(surface.worldPosition, 1.0));
    float4 bounds = r5_sun_view(sunViews, cascade).bounds;
    R5SunShadowVertexOutput output;
    output.sides = float4(clip.xy - bounds.xy, bounds.zw - clip.xy);
    output.surface = r5_caster_vertex(surface, clip);
    return output;
}

R5SunShadowVertexOutput vs_sun_shadow0(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, visibleDrawIndex, 0u,
        sunShadowData[0].viewProjection0);
}

R5SunShadowVertexOutput vs_sun_shadow1(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, visibleDrawIndex, 1u,
        sunShadowData[0].viewProjection1);
}

R5SunShadowVertexOutput vs_sun_shadow2(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, visibleDrawIndex, 2u,
        sunShadowData[0].viewProjection2);
}

#endif

#if defined(XRAY_R5_BINDING_materials) && (defined(XRAY_R5_BINDING_sunShadowData) || \
    defined(XRAY_R5_BINDING_localShadows))
void ps_shadow_caster(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = material.baseTexture;
    // shadow_direct_base_aref.ps of R4 does not use anisotropy either.
    SamplerState linearSampler = materialSamplers[XRAY_R5_SAMPLER_LINEAR];
    float alpha = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
        linearSampler, input.uv0).a;
    if (input.familyIndex == XRAY_R5_FAMILY_LOD)
    {
        float alpha1 = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
            linearSampler, input.lodUv1).a;
        alpha = lerp(alpha, alpha1, input.lodParameters.x) *
            input.lodParameters.y;
    }
    clip(alpha - material.alphaReference);
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_localShadows)
struct R5LocalShadowVertexOutput
{
    R5CasterVertexOutput surface;
    // All tiles share one viewport, so each draw stops at the sides of its own.
    float4 tileSides : SV_ClipDistance0;
};

R5LocalShadowVertexOutput vs_local_shadow(uint vertexIndex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5LocalShadowVertexOutput output;
    R5RigidVertexOutput surface = vs_rigid(vertexIndex, visibleDrawIndex);
    R5LocalShadowRecord shadow = localShadows[
        draws[visibleDrawIndex].flags >> XRAY_R5_DRAW_SHADOW_SHIFT];
    float4 clip = mul(shadow.viewProjection,
        float4(surface.worldPosition, 1.0));
    output.tileSides = float4(clip.w - clip.x, clip.w + clip.x,
        clip.w - clip.y, clip.w + clip.y);
    clip.xy = clip.xy * shadow.atlasTransform.xy +
        clip.w * shadow.atlasTransform.zw;
    output.surface = r5_caster_vertex(surface, clip);
    return output;
}
#endif

#ifdef XRAY_R5_COLOR_OUTPUT_albedo
struct R5GBufferOutput
{
    XRAY_R5_COLOR_OUTPUT_albedo float4 albedo : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_normal float2 normal : SV_Target1;
    XRAY_R5_COLOR_OUTPUT_material float4 material : SV_Target2;
};

// "half" has 16 bits on a device that can calculate with them, and 32 on the others.
// With 32 bits this shader needs too many registers for 16 pixels per thread on Intel
// Xe and gets 8; see "Pixels per thread on Intel" in docs/profiling.md. Coordinates,
// the relief, the alpha cut, and the sum of a bump and its error stay at 32 bits.
void r5_sample_terrain(R5MaterialRecord material, float2 baseUv,
    out half3 detailColor, out half3 detailNormal,
    out half detailGloss)
{
    half4 weights = half4(materialTextures[NonUniformResourceIndex(material.terrainMaskTexture)]
        .Sample(materialSamplers[0], baseUv));
    weights /= max(dot(weights, 1.0), 0.0001);

    uint4 detailIndices = uint4(material.terrainDetailTexture0,
        material.terrainDetailTexture1, material.terrainDetailTexture2,
        material.terrainDetailTexture3);
    uint4 normalIndices = uint4(material.terrainNormalTexture0,
        material.terrainNormalTexture1, material.terrainNormalTexture2,
        material.terrainNormalTexture3);
    float2 detailUv = baseUv * material.detailScale;
    detailColor = 0.0;
    detailNormal = 0.0;
    detailGloss = 0.0;
    [unroll]
    for (uint layer = 0u; layer != 4u; ++layer)
    {
        // Most places have one or two layers. All pixels of the thread decide together,
        // because Sample needs its neighbors.
        [branch]
        if (!WaveActiveAnyTrue(weights[layer] != 0.0))
            continue;
        detailColor += half3(materialTextures[NonUniformResourceIndex(detailIndices[layer])]
            .Sample(materialSamplers[0], detailUv).rgb) * weights[layer];
        half4 packedNormal = half4(materialTextures[NonUniformResourceIndex(normalIndices[layer])]
            .Sample(materialSamplers[0], detailUv).wzyx);
        detailNormal += (packedNormal.xyz - 0.5) * weights[layer];
        detailGloss += packedNormal.w * weights[layer];
    }
    detailNormal.z *= 0.5;
}

// R4 sload.h: a bump map, its compression error, and optional details.
half3 r5_bump_normal(uint normalTexture, uint errorTexture,
    float2 uv, out half packedGloss)
{
    float4 bump = materialTextures[NonUniformResourceIndex(normalTexture)].Sample(
        materialSamplers[0], uv);
    float3 error = 0.5;
    if (errorTexture != XRAY_R5_INVALID_INDEX)
        error = materialTextures[NonUniformResourceIndex(errorTexture)].Sample(
            materialSamplers[0], uv).xyz;
    packedGloss = half(bump.x);
    return half3(bump.wzy + error - 1.0);
}

// R4 sload.h UpdateTC with steep parallax: follows the view into the relief
// whose height is in the alpha of the error texture.
float2 r5_parallax_uv(R5MaterialRecord material, R5RigidVertexOutput input,
    float2 uvDx, float2 uvDy)
{
    const float fadeStart = 8.0;
    const float fadeStop = 12.0;
    float viewDepth = mul(frameData[0].viewProjection,
        float4(input.worldPosition, 1.0)).w;
    if (viewDepth >= fadeStop)
        return input.uv0;

    float3 toCamera = frameData[0].cameraPosition.xyz - input.worldPosition;
    float3 eye = normalize(float3(dot(input.worldTangent, toCamera),
        dot(input.worldBinormal, toCamera), dot(input.worldNormal, toCamera)));
    uint heightIndex = material.normalErrorTexture;
    float steps = lerp(25.0, 5.0, eye.z);
    float stepSize = 1.0 / steps;
    float2 reach = -material.parallaxHeight * eye.xy;
    float2 uv = input.uv0;
    float height = 0.0;
    float bound = 1.0;
    [loop]
    for (int index = 0; index < steps && height < bound; ++index)
    {
        uv += stepSize * reach;
        height = materialTextures[NonUniformResourceIndex(heightIndex)].SampleLevel(
            materialSamplers[0], uv, 0.0).a;
        bound -= stepSize;
    }

    // Between the last two steps.
    uv -= stepSize * reach;
    float previousHeight = materialTextures[NonUniformResourceIndex(heightIndex)].SampleGrad(
        materialSamplers[0], uv, uvDx, uvDy).a;
    float previousGap = bound + stepSize - previousHeight;
    float gap = bound - height;
    float amount = (bound * previousGap - (bound + stepSize) * gap) /
        (previousGap - gap);
    return input.uv0 + reach *
        ((1.0 - amount) * (1.0 - smoothstep(fadeStart, fadeStop, viewDepth)));
}

// The culling sorts the surfaces, so each kind has its own shader. Only a solid one can be
// terrain, and it has no alpha test: with a clip() in the shader, the GPU writes the depth
// only after it. A cutout has one, and can be a far tree or grass.
static const uint R5_SOLID = 0u;
static const uint R5_CUTOUT = 1u;
// It already has its depth from ps_cutout_depth, so the test here only rejects a
// transparent part at the same depth as a leaf. The margin keeps rounding from opening
// holes.
static const uint R5_NEAR_LEAF = 2u;

// Callers pass a literal, which removes branches.
R5GBufferOutput r5_surface(R5RigidVertexOutput input, uint kind)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = material.baseTexture;
    bool near = (input.drawFlags & XRAY_R5_DRAW_NEAR) != 0u;
    float2 uvDx = ddx(input.uv0);
    float2 uvDy = ddy(input.uv0);
    [branch]
    if (near && material.parallaxHeight != 0.0 &&
        material.normalErrorTexture != XRAY_R5_INVALID_INDEX)
        input.uv0 = r5_parallax_uv(material, input, uvDx, uvDy);
    float4 base = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
        materialSamplers[0], input.uv0);
    half3 worldNormal = half3(normalize(input.worldNormal));
    half hemi = half(saturate(input.hemi * material.hemiFactor));
    if ((material.flags & (1u << 8u)) != 0u)
    {
        float4 lightmap = materialTextures[NonUniformResourceIndex(material.lightmapTexture)]
            .SampleLevel(materialSamplers[XRAY_R5_SAMPLER_CLAMP], input.lodUv1, 0.0);
        hemi = half(saturate(lightmap.a * material.hemiFactor));
    }
    if (kind != R5_SOLID && input.familyIndex == XRAY_R5_FAMILY_LOD)
    {
        float4 base1 = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
            materialSamplers[0], input.lodUv1);
        base = lerp(base, base1, input.lodParameters.x);
        base.a *= input.lodParameters.y;
        if (material.normalTexture != XRAY_R5_INVALID_INDEX)
        {
            uint normalIndex = material.normalTexture;
            float4 packedNormal0 = materialTextures[NonUniformResourceIndex(normalIndex)].Sample(
                materialSamplers[0], input.uv0);
            float4 packedNormal1 = materialTextures[NonUniformResourceIndex(normalIndex)].Sample(
                materialSamplers[0], input.lodUv1);
            float4 packedNormal = lerp(
                packedNormal0, packedNormal1, input.lodParameters.x);
            worldNormal = half3(normalize(packedNormal.xyz * 2.0 - 1.0));
            hemi = half(saturate(packedNormal.w * input.lodParameters.z));
        }
    }
    if (kind != R5_SOLID)
        clip(base.a - material.alphaReference + (kind == R5_NEAR_LEAF ? 1.0 / 64.0 : 0.0));

    half3 albedo = half3(base.rgb);
    half3 receiverNormal = worldNormal;
    half gloss = half(material.glossFactor);
    float2 detailUv = input.uv0 * material.detailScale;
    // x, y, z along the tangent, the binormal and the normal.
    half3 bump = half3(0.0, 0.0, 1.0);
    bool bumped = false;
    if (kind == R5_SOLID && (material.flags & 0xffu) == 2u)
    {
        // R4 deffer_impl_flat keeps the terrain hemisphere in the base alpha.
        hemi = half(base.a);
        gloss = 0.001;
        if (near)
        {
            half3 detailColor;
            r5_sample_terrain(material, input.uv0, detailColor, bump, gloss);
            albedo *= 2.0 * detailColor;
            bumped = true;
        }
    }
    else if (kind == R5_SOLID || (input.familyIndex != XRAY_R5_FAMILY_LOD &&
        input.familyIndex != XRAY_R5_FAMILY_DETAIL))
    {
        // R4 uber_deffer picks one shader for each of these combinations.
        bool detailed = near && material.detailTexture != XRAY_R5_INVALID_INDEX;
        half4 detail = 0.5;
        if (detailed)
        {
            detail = half4(materialTextures[NonUniformResourceIndex(material.detailTexture)]
                .Sample(materialSamplers[0], detailUv));
            albedo *= 2.0 * detail.rgb;
        }
        bumped = material.normalTexture != XRAY_R5_INVALID_INDEX;
        if (bumped)
        {
            half packedGloss;
            bump = r5_bump_normal(material.normalTexture,
                material.normalErrorTexture, input.uv0, packedGloss);
            gloss = packedGloss * packedGloss;
            if (detailed && material.detailNormalTexture != XRAY_R5_INVALID_INDEX)
            {
                bump += r5_bump_normal(material.detailNormalTexture,
                    material.detailNormalErrorTexture, detailUv,
                    packedGloss);
                gloss *= 2.0 * packedGloss;
            }
            else
                gloss *= 2.0 * detail.a;
        }
    }
    if (bumped)
    {
        // The square of a short bump is too small for 16 bits.
        float3 bent = half3(input.worldTangent) * bump.x +
            half3(input.worldBinormal) * bump.y + half3(input.worldNormal) * bump.z;
        worldNormal = half3(normalize(bent));
    }

    R5SurfaceData surface;
    surface.albedo = albedo;
    surface.worldNormal = worldNormal;
    surface.receiverNormal = receiverNormal;
    // Details can double it.
    surface.gloss = saturate(gloss);
    surface.hemi = hemi;
    surface.materialCoordinate = material.materialCoordinate;
    surface.emissiveLight = material.emissiveLight;

    R5PackedSurface packed = r5_pack_surface(surface);
    R5GBufferOutput output;
    output.albedo = packed.albedo;
    output.normal = packed.normal;
    output.material = packed.material;
    return output;
}

// Pixels of a thread that have the same surface run together. So a driver can load the
// material once for all of them, and needs no loop at each texture read. On Intel Xe a
// thread has only one triangle.
R5GBufferOutput r5_shared_surface(R5RigidVertexOutput input, uint kind)
{
    R5GBufferOutput output = (R5GBufferOutput)0;
    [loop]
    while (true)
    {
        uint3 surface = uint3(input.materialIndex, input.familyIndex, input.drawFlags);
        uint3 first = WaveReadLaneFirst(surface);
        [branch]
        if (all(surface == first))
        {
            input.materialIndex = first.x;
            input.familyIndex = first.y;
            input.drawFlags = first.z;
            output = r5_surface(input, kind);
            break;
        }
    }
    return output;
}

R5GBufferOutput ps_solid(R5RigidVertexOutput input)
{
    return r5_shared_surface(input, R5_SOLID);
}

R5GBufferOutput ps_cutout(R5RigidVertexOutput input)
{
    return r5_shared_surface(input, R5_CUTOUT);
}

R5GBufferOutput ps_near_leaf(R5RigidVertexOutput input)
{
    return r5_shared_surface(input, R5_NEAR_LEAF);
}
#endif
