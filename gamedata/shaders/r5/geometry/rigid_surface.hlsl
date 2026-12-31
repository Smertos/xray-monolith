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

// What a pixel of the G-buffer knows of its surface.
struct R5SurfaceInput
{
    float4 position;
    float3 worldNormal;
    float3 worldTangent;
    float3 worldBinormal;
    float2 uv0;
    float2 lodUv1;
    float3 lodParameters;
    float hemi;
    uint materialIndex;
    uint familyIndex;
    uint drawFlags;
};

// The same between the shaders. Every slot costs time for each triangle.
struct R5SurfaceVertex
{
    // Invariant, because near solids and near leaves are drawn twice, and the second pass
    // compares its depth with that of the first. DXC ignores "precise" here.
    [[vk::ext_decorate(18)]] float4 position : SV_Position;
    float4 normalAndHemi : TEXCOORD0;
    // A far tree has no axes here, but its blend, opacity and sky light.
    float4 tangentAndU : TEXCOORD1;
    float4 binormalAndV : TEXCOORD2;
    // Of a leaf in the wind, x is the sky light on its back.
    float2 uv1 : TEXCOORD3;
    // Material and family, flags, and the base texture.
    nointerpolation uint3 draw : TEXCOORD4;
};

R5SurfaceInput r5_unpack_surface(R5SurfaceVertex input)
{
    R5SurfaceInput output;
    output.position = input.position;
    output.worldNormal = input.normalAndHemi.xyz;
    output.hemi = input.normalAndHemi.w;
    output.worldTangent = input.tangentAndU.xyz;
    output.worldBinormal = input.binormalAndV.xyz;
    output.uv0 = float2(input.tangentAndU.w, input.binormalAndV.w);
    output.lodUv1 = input.uv1;
    output.lodParameters = input.tangentAndU.xyz;
    output.materialIndex = input.draw.x & 0xffffu;
    output.familyIndex = input.draw.x >> 16u;
    output.drawFlags = input.draw.y;
    return output;
}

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

// Runs "body" with "first" in place of "index". The vertices of a thread come from one
// draw, or from a few. Reading the records once for all of them moves an eighth of the
// data, which was most of the work of these shaders on Intel Xe.
#ifdef XRAY_R5_VERTEX_WAVES
#define R5_ONCE_FOR_EACH(index, first, body) \
    [loop] \
    while (true) \
    { \
        uint first = WaveReadLaneFirst(index); \
        [branch] \
        if (first == index) \
        { \
            body \
            break; \
        } \
    }
// Changes nothing inside "body", where "value" is the same for all. But it keeps DXC from
// moving the read of "value" behind the loop.
#define R5_KEEP_IN_LOOP(value) WaveReadLaneFirst(value)
#else
#define R5_ONCE_FOR_EACH(index, first, body) { uint first = index; body }
#define R5_KEEP_IN_LOOP(value) (value)
#endif

#ifdef XRAY_R5_BINDING_grassBlades
struct R5GrassVertex
{
    float4 position : SV_Position;
    float4 normalAndHemi : TEXCOORD0;
    float2 uv : TEXCOORD1;
    nointerpolation uint baseTexture : TEXCOORD2;
    nointerpolation float packedMaterial : TEXCOORD3;
};

R5GrassVertex vs_grass(uint vertexIndex : SV_VertexID, uint bladeIndex : SV_InstanceID)
{
    R5GrassBlade blade = grassBlades[bladeIndex];
    uint batchIndex = blade.hemiAndBatch >> 8u;
    float3 axisX, axisY;
    r5_grass_axes(blade, axisX, axisY);
    R5GrassVertex output;
    R5_ONCE_FOR_EACH(batchIndex, first,
        R5GrassBatch batch = grassBatches[first];
        uint64_t vertex = r5_vertex_address(batch.vertexAddress, vertexIndex);
        R5VertexPlace place = r5_vertex_place(vertex);
        float3 local = place.position;
        float3 worldPosition = blade.position + blade.scale * (local.x * axisX +
            local.y * axisY + local.z * cross(axisX, axisY));
        worldPosition = r5_grass_position(worldPosition, blade.position.y, place.rigidity,
            batch.wind, batch.wave);
        output.position = mul(frameData[0].viewProjection, float4(worldPosition, 1.0));
        output.normalAndHemi = float4(r5_grass_normal(worldPosition - blade.position, local),
            float(blade.hemiAndBatch & 255u) / 255.0);
        output.uv = r5_vertex_surface(vertex).uv;
        output.baseTexture = batch.baseTexture;
        output.packedMaterial = batch.packedMaterial;
    )
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_draws
struct R5PlacedVertex
{
    float3 localPosition;
    float3 worldPosition;
    bool sways;
};

// Where the instance and the wind put a vertex.
R5PlacedVertex r5_place_vertex(R5DrawRecord draw, R5InstanceRecord instance, uint64_t vertex)
{
    R5VertexPlace place = r5_vertex_place(vertex);
    R5PlacedVertex placed;
    placed.localPosition = place.position;
    placed.worldPosition = r5_transform_position(instance, place.position);
    uint family = r5_draw_family(draw);
    placed.sways = family == XRAY_R5_FAMILY_TREE && (draw.flags & XRAY_R5_DRAW_TREE_STATIC) == 0u;
    [branch]
    if (placed.sways)
        placed.worldPosition = r5_grass_position(placed.worldPosition, instance.worldRow1.w,
            place.rigidity, frameData[0].windDirectionAndStrength, frameData[0].vegetationWave);
    [branch]
    if (family == XRAY_R5_FAMILY_DETAIL)
        placed.worldPosition = r5_grass_position(placed.worldPosition, instance.worldRow1.w,
            place.rigidity, instance.vegetationColorScale, instance.vegetationColorBias);
    return placed;
}

float4 r5_camera_position(R5DrawRecord draw, R5PlacedVertex placed)
{
    return r5_apply_draw_depth_range(r5_draw_clip_position(
        frameData[0], draw.flags, placed.worldPosition), draw.flags);
}

R5SurfaceVertex r5_surface_vertex(uint vertexIndex, R5DrawRecord draw)
{
    R5InstanceRecord instance = instances[r5_draw_instance(draw)];
    uint64_t vertex = r5_vertex_address(draw.vertexAddress, vertexIndex);
    R5PlacedVertex placed = r5_place_vertex(draw, instance, vertex);
    R5VertexSurface source = r5_vertex_surface(vertex);
    uint family = r5_draw_family(draw);
    float hemi = r5_upper_byte(source.normal);
    float backHemi = r5_upper_byte(source.tangent);
    float3 normal;
    float3 tangent;
    float3 binormal;
    float2 uv1 = 0.0;
    [branch]
    if (placed.sways)
    {
        // R4 deffer_tree_bump.vs. Static trees keep the axes of the vertex. Only the
        // directions count, because r5_transform_direction gives them their length.
        normal = placed.localPosition;
        binormal = normal.z * normal.z > 0.99 * 0.99 * dot(normal, normal) ?
            float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
        tangent = cross(normal, binormal);
        binormal = cross(normal, tangent);
    }
    else
    {
        R5VertexExtra extra = r5_vertex_extra(vertex);
        normal = r5_unpack_direction(source.normal);
        tangent = r5_unpack_direction(source.tangent);
        binormal = r5_unpack_direction(extra.binormal);
        uv1 = extra.uv;
        [branch]
        if (family == XRAY_R5_FAMILY_LOD)
            tangent = float3(r5_upper_byte(source.tangent), r5_upper_byte(extra.binormal), extra.hemi);
    }
    normal = r5_transform_direction(instance, normal);
    if (family != XRAY_R5_FAMILY_LOD)
        tangent = r5_transform_direction(instance, tangent);
    if (family == XRAY_R5_FAMILY_TREE)
        hemi = hemi * instance.vegetationColorScale.w + instance.vegetationColorBias.w;
    if (placed.sways)
        uv1.x = backHemi * instance.vegetationColorScale.w + instance.vegetationColorBias.w;
    [branch]
    if ((draw.flags & XRAY_R5_DRAW_OBJECT_LIGHT) != 0u)
        hemi = r5_object_hemi(instance, normal);

    R5SurfaceVertex output;
    output.position = r5_camera_position(draw, placed);
    output.normalAndHemi = float4(normal, hemi);
    output.tangentAndU = float4(tangent, source.uv.x);
    output.binormalAndV = float4(r5_transform_direction(instance, binormal), source.uv.y);
    output.uv1 = uv1;
    output.draw = uint3(r5_draw_material(draw) | family << 16u, draw.flags, r5_draw_texture(draw));
    return output;
}

R5SurfaceVertex vs_rigid(uint vertexIndex : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    R5SurfaceVertex output;
    R5_ONCE_FOR_EACH(drawIndex, first, output = r5_surface_vertex(vertexIndex, draws[first]);)
    return output;
}

struct R5DepthVertex
{
    // Must be the position of vs_rigid in every bit; see R5SurfaceVertex.
    [[vk::ext_decorate(18)]] float4 position : SV_Position;
};

// The same draw for a pass without a pixel shader.
R5DepthVertex vs_solid_depth(uint vertexIndex : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    R5DepthVertex output;
    R5_ONCE_FOR_EACH(drawIndex, first,
        R5DrawRecord draw = draws[first];
        output.position = r5_camera_position(draw, r5_place_vertex(draw,
            instances[r5_draw_instance(draw)], r5_vertex_address(draw.vertexAddress, vertexIndex)));
    )
    return output;
}

#ifdef XRAY_R5_BINDING_materialTextures
// Only what decides whether a pixel exists.
struct R5CasterVertex
{
    float4 position : SV_Position;
    // The second one is for the second picture of a far tree.
    float4 uv : TEXCOORD0;
    nointerpolation uint baseTexture : TEXCOORD1;
    // Blend and opacity of a far tree. Everything else has an opacity below 0.
    nointerpolation float2 farTree : TEXCOORD2;
};
#else
// Opaque casters have no pixel shader. A driver removes only outputs that it can compare
// with the inputs of one.
struct R5CasterVertex
{
    float4 position : SV_Position;
};
#endif

R5CasterVertex r5_caster(R5DrawRecord draw, uint64_t vertex, float4 position)
{
    R5CasterVertex output;
    output.position = position;
#ifdef XRAY_R5_BINDING_materialTextures
    R5VertexSurface source = r5_vertex_surface(vertex);
    output.uv = float4(source.uv, 0.0, 0.0);
    output.baseTexture = r5_draw_texture(draw);
    output.farTree = float2(0.0, -1.0);
    [branch]
    if (r5_draw_family(draw) == XRAY_R5_FAMILY_LOD)
    {
        R5VertexExtra extra = r5_vertex_extra(vertex);
        output.uv.zw = extra.uv;
        output.farTree = float2(r5_upper_byte(source.tangent), r5_upper_byte(extra.binormal));
    }
#endif
    return output;
}

#ifdef XRAY_R5_BINDING_sunShadowData
struct R5SunShadowVertexOutput
{
    R5CasterVertex surface;
    // Drops the triangles beside what the frame reads; leaves there would cost the most.
    // Clipping would also cut the others, but that changes their depths a little.
    float4 sides : SV_CullDistance0;
};

R5SunShadowVertexOutput r5_sun_shadow_vertex(uint vertexIndex,
    uint drawIndex, uint cascade, float4x4 viewProjection)
{
    R5SunShadowVertexOutput output;
    // The culling draws nothing into a map that the frame does not need.
    int4 edges = sunViews[cascade].edges;
    float4 bounds = float4(edges.xy, -edges.zw) / XRAY_R5_SUN_VIEW_SCALE;
    R5_ONCE_FOR_EACH(drawIndex, first,
        R5DrawRecord draw = draws[first];
        uint64_t vertex = r5_vertex_address(draw.vertexAddress, vertexIndex);
        float3 position = r5_place_vertex(
            draw, instances[r5_draw_instance(draw)], vertex).worldPosition;
        float4 clip = mul(viewProjection, float4(position, 1.0));
        output.sides = float4(clip.xy - bounds.xy, bounds.zw - clip.xy);
        output.surface = r5_caster(draw, vertex, clip);
    )
    return output;
}

R5SunShadowVertexOutput vs_sun_shadow0(uint vertexIndex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, drawIndex, 0u, sunShadowData[0].viewProjection0);
}

R5SunShadowVertexOutput vs_sun_shadow1(uint vertexIndex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, drawIndex, 1u, sunShadowData[0].viewProjection1);
}

R5SunShadowVertexOutput vs_sun_shadow2(uint vertexIndex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    return r5_sun_shadow_vertex(vertexIndex, drawIndex, 2u, sunShadowData[0].viewProjection2);
}
#endif

#ifdef XRAY_R5_BINDING_localShadows
struct R5LocalShadowVertexOutput
{
    R5CasterVertex surface;
    // All tiles share one viewport, so each draw stops at the sides of its own.
    float4 tileSides : SV_ClipDistance0;
};

struct R5TileProjection
{
    float4x4 viewProjection;
    float4 atlasTransform;
};

R5TileProjection r5_tile_projection(uint index)
{
    R5TileProjection projection;
    [unroll]
    for (uint row = 0u; row != 4u; ++row)
        projection.viewProjection[row] = R5_KEEP_IN_LOOP(localShadows[index].viewProjection[row]);
    projection.atlasTransform = R5_KEEP_IN_LOOP(localShadows[index].atlasTransform);
    return projection;
}

R5LocalShadowVertexOutput vs_local_shadow(uint vertexIndex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    R5LocalShadowVertexOutput output;
    R5_ONCE_FOR_EACH(drawIndex, first,
        R5DrawRecord draw = draws[first];
        R5TileProjection shadow = r5_tile_projection(draw.flags >> XRAY_R5_DRAW_SHADOW_SHIFT);
        uint64_t vertex = r5_vertex_address(draw.vertexAddress, vertexIndex);
        float3 position = r5_place_vertex(
            draw, instances[r5_draw_instance(draw)], vertex).worldPosition;
        float4 clip = mul(shadow.viewProjection, float4(position, 1.0));
        output.tileSides = float4(clip.w - clip.x, clip.w + clip.x,
            clip.w - clip.y, clip.w + clip.y);
        clip.xy = clip.xy * shadow.atlasTransform.xy + clip.w * shadow.atlasTransform.zw;
        output.surface = r5_caster(draw, vertex, clip);
    )
    return output;
}
#endif

#ifdef XRAY_R5_BINDING_materialTextures
R5CasterVertex r5_occlusion_vertex(uint vertexIndex, uint drawIndex, float4x4 viewProjection)
{
    R5CasterVertex output;
    R5_ONCE_FOR_EACH(drawIndex, first,
        // The maps stay for many frames, so the trees in them do not sway.
        R5DrawRecord draw = draws[first];
        draw.flags |= XRAY_R5_DRAW_TREE_STATIC;
        uint64_t vertex = r5_vertex_address(draw.vertexAddress, vertexIndex);
        float3 position = r5_place_vertex(
            draw, instances[r5_draw_instance(draw)], vertex).worldPosition;
        output = r5_caster(draw, vertex, mul(viewProjection, float4(position, 1.0)));
        // Solid things have other values in the alpha, such as the sky light of terrain.
        if ((draw.surface & XRAY_R5_SURFACE_CUTOUT) == 0u)
            output.baseTexture = XRAY_R5_NO_TEXTURE;
    )
    return output;
}

// Seen along the falling drops.
R5CasterVertex vs_rain_occlusion(uint vertexIndex : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(vertexIndex, drawIndex, frameData[0].rainViewProjection);
}

// Seen from straight above.
R5CasterVertex vs_wet_occlusion(uint vertexIndex : SV_VertexID, uint drawIndex : SV_InstanceID)
{
    return r5_occlusion_vertex(vertexIndex, drawIndex, frameData[0].wetViewProjection);
}
#endif
#endif

// def_aref of R4, and lod.ps for the pictures of far trees.
static const float R5_CUTOUT_ALPHA = 200.0 / 255.0;
static const float R5_FAR_TREE_ALPHA = 96.0 / 255.0;

#ifdef XRAY_R5_BINDING_materialTextures
// The passes with leaves cull nothing. Only some leaves have a back. A shader must return
// right after the discard, because that only turns the pixels into helpers. Those would go on
// into the loop of r5_shared_surface, which can run forever without a pixel that is no helper.
bool r5_no_such_side(R5SurfaceVertex input, bool front)
{
    return !front && (input.draw.y & XRAY_R5_DRAW_TWO_SIDED) == 0u;
}

// Only decides which pixels exist. ps_near_leaf must do the same for such a draw.
void ps_cutout_depth(R5SurfaceVertex input, bool front : SV_IsFrontFace)
{
    [branch]
    if (r5_no_such_side(input, front))
    {
        discard;
        return;
    }
    clip(materialTextures[NonUniformResourceIndex(input.draw.z)].Sample(
        materialSamplers[XRAY_R5_SAMPLER_CUTOUT],
        float2(input.tangentAndU.w, input.binormalAndV.w)).a - R5_CUTOUT_ALPHA);
}

#ifdef XRAY_R5_BINDING_draws
// What stops the rain.
void ps_occlusion(R5CasterVertex input)
{
    [branch]
    if (input.baseTexture == XRAY_R5_NO_TEXTURE)
        return;
    float alpha = materialTextures[NonUniformResourceIndex(input.baseTexture)].Sample(
        materialSamplers[0], input.uv.xy).a;
    clip(alpha - (input.farTree.y >= 0.0 ? R5_FAR_TREE_ALPHA : R5_CUTOUT_ALPHA));
}

void ps_shadow_caster(R5CasterVertex input)
{
    // shadow_direct_base_aref.ps of R4 does not use anisotropy either.
    float alpha = materialTextures[NonUniformResourceIndex(input.baseTexture)].Sample(
        materialSamplers[XRAY_R5_SAMPLER_LINEAR], input.uv.xy).a;
    float reference = R5_CUTOUT_ALPHA;
    [branch]
    if (input.farTree.y >= 0.0)
    {
        float alpha1 = materialTextures[NonUniformResourceIndex(input.baseTexture)].Sample(
            materialSamplers[XRAY_R5_SAMPLER_LINEAR], input.uv.zw).a;
        alpha = lerp(alpha, alpha1, input.farTree.x) * input.farTree.y;
        reference = R5_FAR_TREE_ALPHA;
    }
    clip(alpha - reference);
}
#endif
#endif

#ifdef XRAY_R5_COLOR_OUTPUT_albedo
struct R5GBufferOutput
{
    XRAY_R5_COLOR_OUTPUT_albedo float4 albedo : SV_Target0;
    XRAY_R5_COLOR_OUTPUT_normal float2 normal : SV_Target1;
    XRAY_R5_COLOR_OUTPUT_material float4 material : SV_Target2;
};

#ifdef XRAY_R5_BINDING_materials
// "half" has 16 bits on a device that can calculate with them, and 32 on the others.
// With 32 bits this shader needs too many registers for 16 pixels per thread on Intel
// Xe and gets 8; see "Pixels per thread on Intel" in docs/profiling.md. Coordinates,
// the relief, the alpha cut, and the sum of a bump and its error stay at 32 bits.
void r5_sample_terrain(R5Material material, uint materialIndex, float2 baseUv,
    out half3 detailColor, out half3 detailNormal,
    out half detailGloss)
{
    half4 weights = half4(materialTextures[NonUniformResourceIndex(material.normalTexture)]
        .Sample(materialSamplers[XRAY_R5_SAMPLER_TERRAIN_MASK], baseUv));
    weights /= max(dot(weights, 1.0), 0.0001);

    uint4 layers = materials[materialIndex].terrain;
    uint4 detailIndices = layers & 0xffffu;
    uint4 normalIndices = layers >> 16u;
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
            .Sample(materialSamplers[XRAY_R5_SAMPLER_DETAIL], detailUv).rgb) * weights[layer];
        half4 packedNormal = half4(materialTextures[NonUniformResourceIndex(normalIndices[layer])]
            .Sample(materialSamplers[XRAY_R5_SAMPLER_FINE_BUMP], detailUv).wzyx);
        detailNormal += (packedNormal.xyz - 0.5) * weights[layer];
        detailGloss += packedNormal.w * weights[layer];
    }
    detailNormal.z *= 0.5;
}

// R4 sload.h: a bump map, its compression error, and optional details.
half3 r5_bump_normal(uint normalTexture, uint errorTexture,
    uint bumpSampler, float2 uv, out half packedGloss)
{
    float4 bump = materialTextures[NonUniformResourceIndex(normalTexture)].Sample(
        materialSamplers[bumpSampler], uv);
    float3 error = 0.5;
    if (errorTexture != XRAY_R5_NO_TEXTURE)
        error = materialTextures[NonUniformResourceIndex(errorTexture)].Sample(
            materialSamplers[XRAY_R5_SAMPLER_FINE_BUMP], uv).xyz;
    packedGloss = half(bump.x);
    return half3(bump.wzy + error - 1.0);
}

// R4 sload.h UpdateTC with steep parallax: follows the view into the relief
// whose height is in the alpha of the error texture.
float2 r5_parallax_uv(R5Material material, R5SurfaceInput input,
    float2 uvDx, float2 uvDy)
{
    const float fadeStart = 8.0;
    const float fadeStop = 12.0;
    float3 worldPosition = r5_world_position(frameData[0],
        input.drawFlags & XRAY_R5_DRAW_DOMAIN_MASK, input.position.xy *
        frameData[0].resolutionAndInvResolution.zw * 2.0 - 1.0, input.position.z);
    float viewDepth = mul(frameData[0].viewProjection, float4(worldPosition, 1.0)).w;
    if (viewDepth >= fadeStop)
        return input.uv0;

    float3 toCamera = frameData[0].cameraPosition.xyz - worldPosition;
    float3 eye = normalize(float3(dot(input.worldTangent, toCamera),
        dot(input.worldBinormal, toCamera), dot(input.worldNormal, toCamera)));
    uint heightIndex = material.normalErrorTexture;
    float steps = lerp(25.0, 5.0, eye.z);
    float stepSize = 1.0 / steps;
    float2 reach = -(0.013 * 1.2) * eye.xy;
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
R5GBufferOutput r5_surface(R5SurfaceInput input, uint kind)
{
    R5Material material = r5_material(materials[input.materialIndex]);
    uint textureIndex = material.baseTexture;
    bool near = (input.drawFlags & XRAY_R5_DRAW_NEAR) != 0u;
    float2 uvDx = ddx(input.uv0);
    float2 uvDy = ddy(input.uv0);
    // The culling calls nothing with a relief a near leaf.
    [branch]
    if (kind != R5_NEAR_LEAF && near && (material.flags & XRAY_R5_MATERIAL_RELIEF) != 0u &&
        material.normalErrorTexture != XRAY_R5_NO_TEXTURE)
        input.uv0 = r5_parallax_uv(material, input, uvDx, uvDy);
    float4 base = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
        materialSamplers[kind == R5_SOLID ? 0u : XRAY_R5_SAMPLER_CUTOUT], input.uv0);
    // Without a length of one, because the encoding divides by the length.
    float3 worldNormal = input.worldNormal;
    half hemi = half(saturate(input.hemi));
    if ((material.flags & XRAY_R5_MATERIAL_LIGHTMAPPED) != 0u)
    {
        float4 lightmap = materialTextures[NonUniformResourceIndex(material.lightmapTexture)]
            .SampleLevel(materialSamplers[XRAY_R5_SAMPLER_CLAMP], input.lodUv1, 0.0);
        hemi = half(lightmap.a);
    }
    if (kind == R5_CUTOUT && input.familyIndex == XRAY_R5_FAMILY_LOD)
    {
        float4 base1 = materialTextures[NonUniformResourceIndex(textureIndex)].Sample(
            materialSamplers[0], input.lodUv1);
        base = lerp(base, base1, input.lodParameters.x);
        base.a *= input.lodParameters.y;
        if (material.normalTexture != XRAY_R5_NO_TEXTURE)
        {
            uint normalIndex = material.normalTexture;
            float4 packedNormal0 = materialTextures[NonUniformResourceIndex(normalIndex)].Sample(
                materialSamplers[0], input.uv0);
            float4 packedNormal1 = materialTextures[NonUniformResourceIndex(normalIndex)].Sample(
                materialSamplers[0], input.lodUv1);
            float4 packedNormal = lerp(
                packedNormal0, packedNormal1, input.lodParameters.x);
            worldNormal = packedNormal.xyz * 2.0 - 1.0;
            hemi = half(saturate(packedNormal.w * input.lodParameters.z));
        }
    }
    if (kind != R5_SOLID)
        clip(base.a - (kind != R5_NEAR_LEAF && input.familyIndex == XRAY_R5_FAMILY_LOD ?
            R5_FAR_TREE_ALPHA : R5_CUTOUT_ALPHA) + (kind == R5_NEAR_LEAF ? 1.0 / 64.0 : 0.0));

    half3 albedo = half3(base.rgb);
    float3 receiverNormal = worldNormal;
    half gloss = half(2.0 / 255.0);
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
            r5_sample_terrain(material, input.materialIndex, input.uv0, detailColor, bump, gloss);
            albedo *= 2.0 * detailColor;
            bumped = true;
        }
    }
    else if (kind != R5_CUTOUT || input.familyIndex != XRAY_R5_FAMILY_LOD)
    {
        // R4 uber_deffer picks one shader for each of these combinations.
        bool detailed = near && material.detailTexture != XRAY_R5_NO_TEXTURE;
        half4 detail = 0.5;
        if (detailed)
        {
            detail = half4(materialTextures[NonUniformResourceIndex(material.detailTexture)]
                .Sample(materialSamplers[XRAY_R5_SAMPLER_DETAIL], detailUv));
            albedo *= 2.0 * detail.rgb;
        }
        bumped = material.normalTexture != XRAY_R5_NO_TEXTURE;
        if (bumped)
        {
            half packedGloss;
            bump = r5_bump_normal(material.normalTexture,
                material.normalErrorTexture, XRAY_R5_SAMPLER_BUMP, input.uv0, packedGloss);
            gloss = packedGloss * packedGloss;
            if (detailed && material.detailNormalTexture != XRAY_R5_NO_TEXTURE)
            {
                bump += r5_bump_normal(material.detailNormalTexture,
                    material.detailNormalErrorTexture, XRAY_R5_SAMPLER_FINE_BUMP, detailUv,
                    packedGloss);
                gloss *= 2.0 * packedGloss;
            }
            else
                gloss *= 2.0 * detail.a;
        }
    }
    if (bumped)
    {
        worldNormal = input.worldTangent * bump.x + input.worldBinormal * bump.y +
            input.worldNormal * bump.z;
    }

    R5SurfaceData surface;
    surface.albedo = albedo;
    surface.worldNormal = worldNormal;
    surface.receiverNormal = receiverNormal;
    // Details can double it.
    surface.gloss = saturate(gloss);
    surface.hemi = hemi;
    surface.packedMaterial = material.packedMaterial;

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
R5GBufferOutput r5_shared_surface(R5SurfaceInput input, uint kind)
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

R5GBufferOutput ps_solid(R5SurfaceVertex input)
{
    return r5_shared_surface(r5_unpack_surface(input), R5_SOLID);
}

R5SurfaceInput r5_unpack_side(R5SurfaceVertex input, bool front)
{
    R5SurfaceInput output = r5_unpack_surface(input);
    output.hemi = front ? output.hemi : input.uv1.x;
    return output;
}

R5GBufferOutput ps_cutout(R5SurfaceVertex input, bool front : SV_IsFrontFace)
{
    [branch]
    if (r5_no_such_side(input, front))
    {
        discard;
        return (R5GBufferOutput)0;
    }
    return r5_shared_surface(r5_unpack_side(input, front), R5_CUTOUT);
}

R5GBufferOutput ps_near_leaf(R5SurfaceVertex input, bool front : SV_IsFrontFace)
{
    [branch]
    if (r5_no_such_side(input, front))
    {
        discard;
        return (R5GBufferOutput)0;
    }
    return r5_shared_surface(r5_unpack_side(input, front), R5_NEAR_LEAF);
}
#endif

#ifdef XRAY_R5_BINDING_grassBlades
R5GBufferOutput ps_grass(R5GrassVertex input)
{
    float4 base = materialTextures[NonUniformResourceIndex(input.baseTexture)].Sample(
        materialSamplers[XRAY_R5_SAMPLER_CUTOUT], input.uv);
    clip(base.a - R5_CUTOUT_ALPHA);
    R5GBufferOutput output;
    // def_gloss of R4.
    output.albedo = float4(base.rgb, 2.0 / 255.0);
    output.normal = r5_encode_normal_octahedron(input.normalAndHemi.xyz);
    output.material = float4((output.normal * 127.0 + 127.0) / 255.0,
        input.normalAndHemi.w, input.packedMaterial);
    return output;
}
#endif
#endif
