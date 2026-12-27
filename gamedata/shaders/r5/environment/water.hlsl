#include "common/abi_types.hlsl"
#include "common/forward_blend.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"

// R4 water.vs, water.ps, and waterd.ps.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_sceneCopy Texture2D<float4> sceneCopy;
XRAY_R5_BINDING_waterNormal Texture2D<float4> waterNormal;
XRAY_R5_BINDING_waterDistortion Texture2D<float4> waterDistortion;
XRAY_R5_BINDING_waterFoam Texture2D<float4> waterFoam;
XRAY_R5_BINDING_sky0 TextureCube<float4> sky0;
XRAY_R5_BINDING_sky1 TextureCube<float4> sky1;

static const uint R5_WATER_REGULAR = 0u;
static const uint R5_WATER_RYASKA = 1u;
static const uint R5_WATER_STUDEN = 2u;
static const uint R5_WATER_UNDERGROUND = 3u;

struct R5WaterVertexOutput
{
    float4 position : SV_Position;
    float2 baseUv : TEXCOORD0;
    float4 waveUv : TEXCOORD1;
    float3 worldPosition : TEXCOORD2;
    float3 worldNormal : TEXCOORD3;
    float3 light : COLOR0;
    float fog : TEXCOORD4;
    nointerpolation uint materialIndex : TEXCOORD5;
    nointerpolation uint variant : TEXCOORD6;
};

// Level vertices without a lightmap store their baked light and sun occlusion
// here; see pack_level_vertex_color in R5RenderInterface.cpp.
float4 r5_unpack_vertex_color(float2 packed)
{
    uint2 bits = uint2(int2(round(packed * 32768.0))) & 0xffffu;
    return float4(bits.y & 0xffu, bits.x >> 8u, bits.x & 0xffu, bits.y >> 8u) *
        (1.0 / 255.0);
}

float2 r5_water_wave_uv(R5FrameData frame, float2 uv, float2 position,
    float amplitude)
{
    float angle = frame.timeAndFrame.x * 0.1 +
        dot(position, float2(0.2111, 0.2333) * amplitude);
    return uv + amplitude * float2(sin(angle), cos(angle));
}

R5WaterVertexOutput vs_water(uint drawVertex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    R5FrameData frame = frameData[0];
    R5DrawRecord draw = draws[drawIndex];
    R5GeometryRecord geometry = geometries[draw.geometryIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint vertexIndex = r5_pull_physical_index(geometry, draw, drawVertex);
    float3 position = r5_transform_position(instance,
        r5_pull_physical_position(geometry, vertexIndex));
    float3 normal = r5_transform_direction(instance,
        r5_pull_physical_normal(geometry, vertexIndex));
    float4 vertexColor = r5_unpack_vertex_color(
        r5_pull_physical_lod_uv1(geometry, vertexIndex));
    float hemi = r5_pull_physical_hemi(geometry, vertexIndex);

    R5WaterVertexOutput output;
    output.fog = r5_forward_fog(frame, position);
    position.y += sin(frame.timeAndFrame.x +
        dot(position, float3(0.11, 0.13, 0.07) * 25.0)) / 60.0;
    output.position = mul(frame.viewProjection, float4(position, 1.0));
    output.worldPosition = position;
    output.worldNormal = normal;
    output.baseUv = r5_pull_physical_uv0(geometry, vertexIndex);
    output.waveUv.xy =
        r5_water_wave_uv(frame, output.baseUv, position.xz, 0.15);
    output.waveUv.zw =
        r5_water_wave_uv(frame, output.baseUv * 1.1, position.xz, 0.55);
    output.light = vertexColor.rgb +
        frame.forwardHemi.rgb * (0.5 + 0.5 * normal.y) * hemi +
        frame.forwardSun.rgb * dot(normal, -frame.sunDirection.xyz) * vertexColor.a +
        frame.forwardAmbientAndWater.rgb;
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.variant = (draw.flags >> XRAY_R5_DRAW_WATER_SHIFT) & 3u;
    return output;
}

// The canonical vertex has no tangents, so the texture axes come from the
// screen-space derivatives.
float3 r5_water_normal(R5WaterVertexOutput input)
{
    float3 wave =
        waterNormal.Sample(materialSamplers[0], input.waveUv.xy).xyz +
        waterNormal.Sample(materialSamplers[0], input.waveUv.zw).xyz - 1.0;
    float3 normal = normalize(input.worldNormal);
    float3 dpdx = ddx(input.worldPosition);
    float3 dpdy = ddy(input.worldPosition);
    float2 duvdx = ddx(input.baseUv);
    float2 duvdy = ddy(input.baseUv);
    float determinant = duvdx.x * duvdy.y - duvdx.y * duvdy.x;
    if (abs(determinant) < 1e-12)
        return normal;
    float3 tangent =
        normalize((dpdx * duvdy.y - dpdy * duvdx.y) / determinant);
    float3 bitangent =
        normalize((dpdy * duvdx.x - dpdx * duvdy.x) / determinant);
    return normalize(
        tangent * wave.x + bitangent * wave.y + normal * wave.z);
}

// R4 blends waterd at half strength into its distortion mask, and moves the
// final image by the mask * 0.05. Here only the scene below the water moves.
float3 r5_water_background(R5WaterVertexOutput input, R5FrameData frame,
    float baseAlpha, float waterDepth)
{
    int2 pixel = int2(input.position.xy);
    float2 distortion = 0.5 *
        (waterDistortion.Sample(materialSamplers[0], input.waveUv.xy).xy +
            waterDistortion.Sample(materialSamplers[0], input.waveUv.zw).xy);
    float2 offset = (distortion - 0.5) * (1.0 - baseAlpha) *
        saturate(5.0 * waterDepth) * (0.5 * 0.5 * 0.05);
    int2 size = int2(frame.resolutionAndInvResolution.xy);
    int2 moved = clamp(int2(input.position.xy +
        offset * frame.resolutionAndInvResolution.xy), int2(0, 0), size - 1);
    // Do not pull in a surface in front of the water.
    if (depthTexture.Load(int3(moved, 0)) < input.position.z)
        moved = pixel;
    return saturate(sceneCopy.Load(int3(moved, 0)).rgb);
}

struct R5WaterOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
};

R5WaterOutput ps_water(R5WaterVertexOutput input)
{
    R5FrameData frame = frameData[0];
    R5MaterialRecord material = materials[input.materialIndex];
    float4 base = materialTextures[NonUniformResourceIndex(material.baseTexture)]
        .Sample(materialSamplers[0], input.baseUv);
    float3 normal = r5_water_normal(input);
    float3 view = normalize(input.worldPosition - frame.cameraPosition.xyz);
    float3 reflected = reflect(view, normal);
    bool reflective = input.variant != R5_WATER_UNDERGROUND;
    float waterIntensity = frame.forwardAmbientAndWater.w;

    if (input.variant == R5_WATER_RYASKA)
        base.rgb *= input.light;
    float3 color = base.rgb;
    if (reflective)
    {
        float3 direction = float3(reflected.x, reflected.y * 2.0 - 1.0, reflected.z);
        float3 environment = lerp(
            sky0.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
            sky1.SampleLevel(materialSamplers[0], direction, 0.0).rgb,
            saturate(frame.skyColorAndWeight.w));
        color = lerp(environment, base.rgb, base.a);
        // R4 specular_phong.
        color += 4.0 * frame.forwardSun.rgb * pow(abs(dot(
            normalize(view + frame.sunDirection.xyz), normal)), 256.0);
    }
    color *= input.light * 2.0;

    float alpha = 0.55 + 0.25 * pow(saturate(dot(reflected, view)), 9.0);
    float waterDepth = r5_scene_view_depth(frame, input.position.xy,
        depthTexture.Load(int3(input.position.xy, 0))) -
        dot(frame.viewProjection[3], float4(input.worldPosition, 1.0));
    if (frame.rendererSettings0.z != 0u)
    {
        color = lerp(0.1 * waterIntensity, color, alpha);
        alpha = max(1.0 - exp(-4.0 * waterDepth),
            min(alpha, saturate(waterDepth)));
        if (input.variant == R5_WATER_STUDEN)
        {
            float4 foam = waterFoam.Sample(materialSamplers[0], input.baseUv);
            foam.rgb *= waterIntensity;
            float depth = saturate(
                -waterDepth * dot(normalize(input.worldNormal), view));
            float shore = foam.a * smoothstep(0.025, 0.05, depth) *
                smoothstep(0.1, 0.075, depth);
            color = lerp(color, foam.rgb, shore);
            alpha = lerp(alpha, foam.a, shore);
        }
    }
    color = lerp(frame.fogColor.rgb, color, input.fog);
    alpha *= input.fog * input.fog;

    float3 background =
        r5_water_background(input, frame, base.a, waterDepth);
    R5WaterOutput output;
    output.sceneColor = float4(
        lerp(background, saturate(color), saturate(alpha)), 1.0);
    return output;
}
