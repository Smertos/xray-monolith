#include "common/abi_types.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"
#include "common/surface.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
#ifdef XRAY_R5_BINDING_sunShadowData
XRAY_R5_BINDING_sunShadowData StructuredBuffer<R5SunShadowData> sunShadowData;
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
#ifdef XRAY_R5_BINDING_dynamicIndexData
XRAY_R5_BINDING_dynamicIndexData ByteAddressBuffer dynamicIndexData;
#endif
#ifdef XRAY_R5_BINDING_dynamicVertexData
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;
#endif
#ifdef XRAY_R5_BINDING_materials
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
#endif
#ifdef XRAY_R5_BINDING_materialTextures
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
#endif
#ifdef XRAY_R5_BINDING_materialSamplers
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#endif
#ifdef XRAY_R5_BINDING_skins
XRAY_R5_BINDING_skins StructuredBuffer<R5SkinMatrix> skins;
#endif

struct R5RigidVertexOutput
{
    float4 position : SV_Position;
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
R5RigidVertexOutput vs_grass(uint indexInMesh : SV_VertexID, uint bladeIndex : SV_InstanceID)
{
    R5GrassBlade blade = grassBlades[bladeIndex];
    R5GrassBatch batch = grassBatches[blade.hemiAndBatch >> 8];
    R5GeometryRecord geometry = geometries[batch.geometryIndex];
    uint vertexIndex = r5_pull_physical_index(geometry, (R5DrawRecord)0, indexInMesh);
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
R5RigidVertexOutput vs_rigid(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5DrawRecord draw = draws[visibleDrawIndex];
    bool dynamicGeometry =
        (draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) != 0u;
    bool vegetation = draw.familyIndex == XRAY_R5_FAMILY_TREE;
    bool lod = draw.familyIndex == XRAY_R5_FAMILY_LOD;
    bool detail = draw.familyIndex == XRAY_R5_FAMILY_DETAIL;
    R5GeometryRecord geometry;
    uint vertexIndex;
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
        vertexIndex = r5_pull_index(
            dynamicIndexData, geometry, draw, indirectVertex);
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
        vertexIndex = r5_pull_physical_index(geometry, draw, indirectVertex);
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
#endif

#ifdef XRAY_R5_BINDING_skins
R5RigidVertexOutput vs_skinned(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5DrawRecord draw = draws[visibleDrawIndex];
    R5GeometryRecord geometry = geometries[draw.geometryIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint vertexIndex = r5_pull_physical_index(geometry, draw, indirectVertex);
    float3 localPosition = r5_pull_physical_position(geometry, vertexIndex);
    float3 localNormal = r5_pull_physical_normal(geometry, vertexIndex);
    uint2 localTangents = r5_pull_physical_tangents(geometry, vertexIndex);
    uint4 boneIndices = r5_pull_physical_bone_indices(geometry, vertexIndex);
    float4 boneWeights = r5_pull_physical_bone_weights(geometry, vertexIndex);
    boneWeights /= max(dot(boneWeights, 1.0), 0.0001);

    float3 skinnedPosition = 0.0;
    float3 skinnedNormal = 0.0;
    float3 skinnedTangent = 0.0;
    float3 skinnedBinormal = 0.0;
    [unroll]
    for (uint influence = 0u; influence != 4u; ++influence)
    {
        R5SkinMatrix skin = skins[instance.skinPaletteOffset + boneIndices[influence]];
        skinnedPosition += r5_skin_position(skin, localPosition) * boneWeights[influence];
        skinnedNormal += r5_skin_direction(skin, localNormal) * boneWeights[influence];
        skinnedTangent += r5_skin_direction(skin,
            r5_unpack_direction(localTangents.x)) * boneWeights[influence];
        skinnedBinormal += r5_skin_direction(skin,
            r5_unpack_direction(localTangents.y)) * boneWeights[influence];
    }
    float3 worldPosition = r5_transform_position(instance, skinnedPosition);

    R5RigidVertexOutput output;
    output.position = r5_apply_draw_depth_range(
        r5_draw_clip_position(frameData[0], draw.flags, worldPosition), draw.flags);
    output.worldPosition = worldPosition;
    output.worldNormal = r5_transform_direction(instance, normalize(skinnedNormal));
    output.worldTangent = r5_transform_direction(instance, skinnedTangent);
    output.worldBinormal = r5_transform_direction(instance, skinnedBinormal);
    output.uv0 = r5_pull_physical_uv0(geometry, vertexIndex);
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.hemi = r5_pull_physical_hemi(geometry, vertexIndex);
    output.lodUv1 = output.uv0;
    output.lodParameters = float3(0.0, 1.0, 1.0);
    output.familyIndex = draw.familyIndex;
    output.drawFlags = draw.flags;
    return output;
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_skins)
R5RigidVertexOutput r5_occlusion_vertex(uint indirectVertex,
    uint visibleDrawIndex, float4x4 viewProjection)
{
    R5DrawRecord draw = draws[visibleDrawIndex];
    bool skinned = draw.familyIndex == XRAY_R5_FAMILY_SKINNED_OPAQUE ||
        draw.familyIndex == XRAY_R5_FAMILY_SKINNED_ALPHA_TEST;
    R5RigidVertexOutput output;
    [branch]
    if (skinned)
        output = vs_skinned(indirectVertex, visibleDrawIndex);
    else
        output = vs_rigid(indirectVertex, visibleDrawIndex);
    if ((draw.flags & XRAY_R5_DRAW_DOMAIN_MASK) != XRAY_R5_DRAW_DOMAIN_WORLD)
        output.position = float4(2.0, 2.0, 2.0, 1.0);
    else
        output.position = mul(viewProjection, float4(output.worldPosition, 1.0));
    return output;
}

// Seen along the falling drops.
R5RigidVertexOutput vs_rain_occlusion(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(indirectVertex, visibleDrawIndex,
        frameData[0].rainViewProjection);
}

// Seen from straight above.
R5RigidVertexOutput vs_wet_occlusion(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(indirectVertex, visibleDrawIndex,
        frameData[0].wetViewProjection);
}

void ps_rain_occlusion(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    uint samplerIndex = NonUniformResourceIndex(material.samplerIndex);
    float alpha = materialTextures[textureIndex].Sample(
        materialSamplers[samplerIndex], input.uv0).a;
    clip(alpha - material.alphaReference);
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_sunShadowData)
R5RigidVertexOutput r5_sun_shadow_vertex(uint indirectVertex,
    uint visibleDrawIndex, uint cascadeIndex)
{
    R5RigidVertexOutput output = vs_rigid(indirectVertex, visibleDrawIndex);
    if (cascadeIndex == 0u)
        output.position = mul(sunShadowData[0].viewProjection0,
            float4(output.worldPosition, 1.0));
    else if (cascadeIndex == 1u)
        output.position = mul(sunShadowData[0].viewProjection1,
            float4(output.worldPosition, 1.0));
    else
        output.position = mul(sunShadowData[0].viewProjection2,
            float4(output.worldPosition, 1.0));
    return output;
}

R5RigidVertexOutput vs_sun_shadow0(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(indirectVertex, visibleDrawIndex, 0u);
}

R5RigidVertexOutput vs_sun_shadow1(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(indirectVertex, visibleDrawIndex, 1u);
}

R5RigidVertexOutput vs_sun_shadow2(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(indirectVertex, visibleDrawIndex, 2u);
}

#endif

#if defined(XRAY_R5_BINDING_materials) && (defined(XRAY_R5_BINDING_sunShadowData) || \
    defined(XRAY_R5_BINDING_localShadows))
void ps_shadow_caster(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    uint samplerIndex = NonUniformResourceIndex(material.samplerIndex);
    float alpha = materialTextures[textureIndex].Sample(
        materialSamplers[samplerIndex], input.uv0).a;
    if (input.familyIndex == XRAY_R5_FAMILY_LOD)
    {
        float alpha1 = materialTextures[textureIndex].Sample(
            materialSamplers[samplerIndex], input.lodUv1).a;
        alpha = lerp(alpha, alpha1, input.lodParameters.x) *
            input.lodParameters.y;
    }
    clip(alpha - material.alphaReference);
}
#endif

#if defined(XRAY_R5_BINDING_dynamicGeometries) && defined(XRAY_R5_BINDING_localShadows)
struct R5LocalShadowVertexOutput
{
    R5RigidVertexOutput surface;
    // All tiles share one viewport, so each draw stops at the sides of its own.
    float4 tileSides : SV_ClipDistance0;
};

R5LocalShadowVertexOutput vs_local_shadow(uint indirectVertex : SV_VertexID,
    uint visibleDrawIndex : SV_InstanceID)
{
    R5LocalShadowVertexOutput output;
    output.surface = vs_rigid(indirectVertex, visibleDrawIndex);
    R5LocalShadowRecord shadow = localShadows[
        draws[visibleDrawIndex].flags >> XRAY_R5_DRAW_SHADOW_SHIFT];
    float4 clip = mul(shadow.viewProjection,
        float4(output.surface.worldPosition, 1.0));
    output.tileSides = float4(clip.w - clip.x, clip.w + clip.x,
        clip.w - clip.y, clip.w + clip.y);
    clip.xy = clip.xy * shadow.atlasTransform.xy +
        clip.w * shadow.atlasTransform.zw;
    output.surface.position = clip;
    return output;
}
#endif

#ifdef XRAY_R5_COLOR_OUTPUT_albedo
struct R5GBufferOutput
{
    XRAY_R5_COLOR_OUTPUT_albedo float4 albedo : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_normalGloss float4 normalGloss : SV_Target1;
    XRAY_R5_COLOR_OUTPUT_material float4 material : SV_Target2;
};

void r5_sample_terrain(R5MaterialRecord material, float2 baseUv,
    uint samplerIndex, out float3 detailColor, out float3 detailNormal,
    out float detailGloss)
{
    uint maskIndex = NonUniformResourceIndex(material.terrainMaskTexture);
    float4 weights = materialTextures[maskIndex].Sample(
        materialSamplers[samplerIndex], baseUv);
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
        uint detailIndex = NonUniformResourceIndex(detailIndices[layer]);
        uint normalIndex = NonUniformResourceIndex(normalIndices[layer]);
        detailColor += materialTextures[detailIndex].Sample(
            materialSamplers[samplerIndex], detailUv).rgb * weights[layer];
        float4 packedNormal = materialTextures[normalIndex].Sample(
            materialSamplers[samplerIndex], detailUv).wzyx;
        detailNormal += (packedNormal.xyz - 0.5) * weights[layer];
        detailGloss += packedNormal.w * weights[layer];
    }
    detailNormal.z *= 0.5;
}

// R4 sload.h: a bump map, its compression error, and optional details.
float3 r5_bump_normal(uint normalTexture, uint errorTexture,
    uint samplerIndex, float2 uv, out float packedGloss)
{
    float4 bump = materialTextures[NonUniformResourceIndex(normalTexture)].Sample(
        materialSamplers[samplerIndex], uv);
    float3 error = 0.5;
    if (errorTexture != XRAY_R5_INVALID_INDEX)
        error = materialTextures[NonUniformResourceIndex(errorTexture)].Sample(
            materialSamplers[samplerIndex], uv).xyz;
    packedGloss = bump.x;
    return bump.wzy + error - 1.0;
}

// R4 sload.h UpdateTC with steep parallax: follows the view into the relief
// whose height is in the alpha of the error texture.
float2 r5_parallax_uv(R5MaterialRecord material, uint samplerIndex,
    R5RigidVertexOutput input, float2 uvDx, float2 uvDy)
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
    uint heightIndex = NonUniformResourceIndex(material.normalErrorTexture);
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
        height = materialTextures[heightIndex].SampleLevel(
            materialSamplers[samplerIndex], uv, 0.0).a;
        bound -= stepSize;
    }

    // Between the last two steps.
    uv -= stepSize * reach;
    float previousHeight = materialTextures[heightIndex].SampleGrad(
        materialSamplers[samplerIndex], uv, uvDx, uvDy).a;
    float previousGap = bound + stepSize - previousHeight;
    float gap = bound - height;
    float amount = (bound * previousGap - (bound + stepSize) * gap) /
        (previousGap - gap);
    return input.uv0 + reach *
        ((1.0 - amount) * (1.0 - smoothstep(fadeStart, fadeStop, viewDepth)));
}

R5GBufferOutput ps_surface(R5RigidVertexOutput input)
{
    R5MaterialRecord material = materials[input.materialIndex];
    uint textureIndex = NonUniformResourceIndex(material.baseTexture);
    uint samplerIndex = NonUniformResourceIndex(material.samplerIndex);
    bool near = (input.drawFlags & XRAY_R5_DRAW_NEAR) != 0u;
    float2 uvDx = ddx(input.uv0);
    float2 uvDy = ddy(input.uv0);
    [branch]
    if (near && material.parallaxHeight != 0.0 &&
        material.normalErrorTexture != XRAY_R5_INVALID_INDEX)
        input.uv0 = r5_parallax_uv(material, samplerIndex, input, uvDx, uvDy);
    float4 base = materialTextures[textureIndex].Sample(
        materialSamplers[samplerIndex], input.uv0);
    float3 worldNormal = normalize(input.worldNormal);
    float hemi = saturate(input.hemi * material.hemiFactor);
    if ((material.flags & (1u << 8u)) != 0u)
    {
        uint lightmapIndex = NonUniformResourceIndex(material.lightmapTexture);
        float4 lightmap = materialTextures[lightmapIndex].SampleLevel(
            materialSamplers[XRAY_R5_SAMPLER_CLAMP], input.lodUv1, 0.0);
        hemi = saturate(lightmap.a * material.hemiFactor);
    }
    if (input.familyIndex == XRAY_R5_FAMILY_LOD)
    {
        float4 base1 = materialTextures[textureIndex].Sample(
            materialSamplers[samplerIndex], input.lodUv1);
        base = lerp(base, base1, input.lodParameters.x);
        base.a *= input.lodParameters.y;
        if (material.normalTexture != XRAY_R5_INVALID_INDEX)
        {
            uint normalIndex = NonUniformResourceIndex(material.normalTexture);
            float4 packedNormal0 = materialTextures[normalIndex].Sample(
                materialSamplers[samplerIndex], input.uv0);
            float4 packedNormal1 = materialTextures[normalIndex].Sample(
                materialSamplers[samplerIndex], input.lodUv1);
            float4 packedNormal = lerp(
                packedNormal0, packedNormal1, input.lodParameters.x);
            worldNormal = normalize(packedNormal.xyz * 2.0 - 1.0);
            hemi = saturate(packedNormal.w * input.lodParameters.z);
        }
    }
    clip(base.a - material.alphaReference);

    float3 receiverNormal = worldNormal;
    float gloss = material.glossFactor;
    float2 detailUv = input.uv0 * material.detailScale;
    // x, y, z along the tangent, the binormal and the normal.
    float3 bump = float3(0.0, 0.0, 1.0);
    bool bumped = false;
    if ((material.flags & 0xffu) == 2u)
    {
        // R4 deffer_impl_flat keeps the terrain hemisphere in the base alpha.
        hemi = base.a;
        gloss = 0.001;
        if (near)
        {
            float3 detailColor;
            r5_sample_terrain(material, input.uv0, samplerIndex,
                detailColor, bump, gloss);
            base.rgb *= 2.0 * detailColor;
            bumped = true;
        }
    }
    else if (input.familyIndex != XRAY_R5_FAMILY_LOD &&
        input.familyIndex != XRAY_R5_FAMILY_DETAIL)
    {
        // R4 uber_deffer picks one shader for each of these combinations.
        bool detailed = near && material.detailTexture != XRAY_R5_INVALID_INDEX;
        float4 detail = 0.5;
        if (detailed)
        {
            detail = materialTextures[NonUniformResourceIndex(material.detailTexture)]
                .Sample(materialSamplers[samplerIndex], detailUv);
            base.rgb *= 2.0 * detail.rgb;
        }
        bumped = material.normalTexture != XRAY_R5_INVALID_INDEX;
        if (bumped)
        {
            float packedGloss;
            bump = r5_bump_normal(material.normalTexture,
                material.normalErrorTexture, samplerIndex, input.uv0, packedGloss);
            gloss = packedGloss * packedGloss;
            if (detailed && material.detailNormalTexture != XRAY_R5_INVALID_INDEX)
            {
                bump += r5_bump_normal(material.detailNormalTexture,
                    material.detailNormalErrorTexture, samplerIndex, detailUv,
                    packedGloss);
                gloss *= 2.0 * packedGloss;
            }
            else
                gloss *= 2.0 * detail.a;
        }
    }
    if (bumped)
        worldNormal = normalize(input.worldTangent * bump.x +
            input.worldBinormal * bump.y + input.worldNormal * bump.z);

    R5SurfaceData surface;
    surface.albedo = base.rgb;
    surface.worldNormal = worldNormal;
    surface.receiverNormal = receiverNormal;
    // R4 keeps the gloss in 8 bits. Details can double it.
    surface.gloss = saturate(gloss);
    surface.hemi = hemi;
    surface.materialCoordinate = material.materialCoordinate;
    surface.emissiveLight = material.emissiveLight;

    R5GBufferOutput output;
    output.albedo = float4(surface.albedo,
        r5_encode_draw_domain(input.drawFlags & XRAY_R5_DRAW_DOMAIN_MASK));
    output.normalGloss = float4(r5_encode_normal_octahedron(surface.worldNormal),
        surface.gloss, surface.hemi);
    output.material = float4(
        surface.materialCoordinate, surface.emissiveLight,
        r5_encode_normal_octahedron(surface.receiverNormal));
    return output;
}
#endif
