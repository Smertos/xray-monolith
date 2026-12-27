#include "common/abi_types.hlsl"
#include "common/forward_blend.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"

// Everything that R4 blends over the finished scene: particles, glass, and the
// other forward surfaces. One pass draws them all, because they are sorted
// together. A second pass draws those that distort the image into a mask.

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_geometries StructuredBuffer<R5GeometryRecord> geometries;
XRAY_R5_BINDING_dynamicGeometries StructuredBuffer<R5GeometryRecord> dynamicGeometries;
XRAY_R5_BINDING_instances StructuredBuffer<R5InstanceRecord> instances;
XRAY_R5_BINDING_draws StructuredBuffer<R5DrawRecord> draws;
XRAY_R5_BINDING_dynamicIndexData ByteAddressBuffer dynamicIndexData;
XRAY_R5_BINDING_dynamicVertexData ByteAddressBuffer dynamicVertexData;
XRAY_R5_BINDING_materials StructuredBuffer<R5MaterialRecord> materials;
XRAY_R5_BINDING_materialTextures Texture2D<float4> materialTextures[];
XRAY_R5_BINDING_materialSamplers SamplerState materialSamplers[16];
#ifdef XRAY_R5_BINDING_environment0
XRAY_R5_BINDING_environment0 TextureCube<float4> environment0;
XRAY_R5_BINDING_reflectionWeapon TextureCube<float4> reflectionWeapon;
XRAY_R5_BINDING_reflectionWindow TextureCube<float4> reflectionWindow;
XRAY_R5_BINDING_reflectionCone TextureCube<float4> reflectionCone;
XRAY_R5_BINDING_depthTexture Texture2D<float> depthTexture;
XRAY_R5_BINDING_pdaImage Texture2D<float4> pdaImage;
#endif

// R5TransparentKind in R5OrderedDraws.h.
static const uint R5_TRANSPARENT_PARTICLE = 0u;
static const uint R5_TRANSPARENT_MODEL = 1u;
static const uint R5_TRANSPARENT_MODEL_REFLECTION = 2u;
static const uint R5_TRANSPARENT_LEVEL = 3u;
static const uint R5_TRANSPARENT_LEVEL_REFLECTION = 4u;
static const uint R5_TRANSPARENT_LIGHT_PLANE = 5u;
static const uint R5_TRANSPARENT_FADED = 6u;
static const uint R5_TRANSPARENT_FADED_ALPHA = 7u;
static const uint R5_TRANSPARENT_SIGHT_DOT = 8u;
static const uint R5_TRANSPARENT_PLAIN = 9u;
static const uint R5_TRANSPARENT_PLAIN_SKY = 10u;
static const uint R5_TRANSPARENT_PDA_SCREEN = 11u;

struct R5TransparentVertexOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    // Vertex color of particles, light of surfaces; alpha fades with the angle.
    float4 color : COLOR0;
    float fog : TEXCOORD1;
    float clipDepth : TEXCOORD2;
    float2 lightmapUv : TEXCOORD3;
    float3 reflection : TEXCOORD4;
    // The light that the hemisphere lightmap and the sun lightmap scale.
    float3 hemiLight : TEXCOORD5;
    float3 sunLight : TEXCOORD6;
    nointerpolation uint materialIndex : TEXCOORD7;
    nointerpolation uint drawFlags : TEXCOORD8;
};

uint r5_transparent_kind(uint drawFlags)
{
    return (drawFlags >> XRAY_R5_DRAW_KIND_SHIFT) & XRAY_R5_DRAW_KIND_MASK;
}

// Sprites carry their color in the vertices, and have no back.
bool r5_is_sprite(uint kind)
{
    return kind == R5_TRANSPARENT_PARTICLE || kind == R5_TRANSPARENT_PLAIN ||
        kind == R5_TRANSPARENT_PLAIN_SKY;
}

// R5Fade in R5OrderedDraws.h.
float r5_surface_fade(uint drawFlags, float facing)
{
    switch ((drawFlags >> XRAY_R5_DRAW_VARIANT_SHIFT) & 3u)
    {
    case 1u: return 1.0 - facing;
    case 2u: return 1.3 * (1.0 - facing);
    case 3u: return 0.9 * facing;
    }
    return facing;
}

R5TransparentVertexOutput vs_transparent(uint drawVertex : SV_VertexID,
    uint drawIndex : SV_InstanceID)
{
    R5FrameData frame = frameData[0];
    R5DrawRecord draw = draws[drawIndex];
    R5InstanceRecord instance = instances[draw.instanceIndex];
    uint kind = r5_transparent_kind(draw.flags);
    R5TransparentVertexOutput output;
    float3 localPosition;
    float3 localNormal;
    float hemi;
    uint packedColor = 0u;
    // As in vs_rigid, only a branch keeps a draw from reading the other buffers.
    [branch]
    if ((draw.flags & XRAY_R5_DRAW_DYNAMIC_GEOMETRY) != 0u)
    {
        R5GeometryRecord geometry = dynamicGeometries[draw.geometryIndex];
        uint vertexIndex = r5_pull_index(
            dynamicIndexData, geometry, draw, drawVertex);
        localPosition = r5_pull_position(dynamicVertexData, geometry, vertexIndex);
        localNormal = r5_pull_normal(dynamicVertexData, geometry, vertexIndex);
        hemi = r5_pull_hemi(dynamicVertexData, geometry, vertexIndex);
        output.uv = r5_pull_uv0(dynamicVertexData, geometry, vertexIndex);
        output.lightmapUv = r5_pull_lod_uv1(dynamicVertexData, geometry, vertexIndex);
        packedColor = dynamicVertexData.Load(r5_vertex_address(
            geometry, vertexIndex, geometry.normalOffsetBytes));
    }
    else
    {
        R5GeometryRecord geometry = geometries[draw.geometryIndex];
        uint vertexIndex = r5_pull_physical_index(geometry, draw, drawVertex);
        localPosition = r5_pull_physical_position(geometry, vertexIndex);
        localNormal = r5_pull_physical_normal(geometry, vertexIndex);
        hemi = r5_pull_physical_hemi(geometry, vertexIndex);
        output.uv = r5_pull_physical_uv0(geometry, vertexIndex);
        output.lightmapUv = r5_pull_physical_lod_uv1(geometry, vertexIndex);
    }
    float3 worldPosition = r5_transform_position(instance, localPosition);
    float4 clipPosition = mul(r5_draw_view_projection(frame, draw.flags),
        float4(worldPosition, 1.0));
    output.position = r5_apply_draw_depth_range(clipPosition, draw.flags);
    output.clipDepth = clipPosition.z;
    output.fog = r5_forward_fog(frame, worldPosition);
    output.reflection = 0.0;
    output.hemiLight = 0.0;
    output.sunLight = 0.0;
    output.materialIndex = draw.materialIndex == XRAY_R5_INVALID_INDEX ?
        instance.materialIndex : draw.materialIndex;
    output.drawFlags = draw.flags;
    // effects_sun.vs.
    if (kind == R5_TRANSPARENT_PLAIN_SKY)
        output.position.z = output.position.w;
    if (r5_is_sprite(kind))
    {
        output.color = float4(
            float((packedColor >> 16u) & 0xffu),
            float((packedColor >> 8u) & 0xffu),
            float(packedColor & 0xffu),
            float((packedColor >> 24u) & 0xffu)) * (1.0 / 255.0);
        return output;
    }

    float3 normal = r5_transform_direction(instance, localNormal);
    // vert.vs and lmape.vs do not swizzle their D3DCOLOR normal, so R4 shades
    // these level surfaces with x and z exchanged.
    if (kind == R5_TRANSPARENT_LEVEL || kind == R5_TRANSPARENT_LEVEL_REFLECTION)
        normal = normal.zyx;
    float3 direction = normalize(worldPosition - frame.cameraPosition.xyz);
    output.reflection = reflect(direction, normal);
    output.color = r5_surface_fade(draw.flags, abs(dot(direction, normal)));
    if (kind == R5_TRANSPARENT_MODEL || kind == R5_TRANSPARENT_MODEL_REFLECTION)
    {
        output.color.rgb = r5_forward_model_light(frame, normal, float2(
            instance.vegetationColorScale.w, instance.vegetationColorBias.w));
    }
    else if (kind == R5_TRANSPARENT_LEVEL)
    {
        output.color.rgb = r5_forward_level_light(frame, normal, hemi,
            r5_unpack_vertex_color(output.lightmapUv));
    }
    else if (kind == R5_TRANSPARENT_LEVEL_REFLECTION)
    {
        output.hemiLight = r5_forward_hemi_light(frame, normal);
        output.sunLight = r5_forward_sun_light(frame, normal);
    }
    return output;
}

#ifdef XRAY_R5_BINDING_depthTexture
// particle.ps.
float4 r5_shade_particle(R5FrameData frame, R5TransparentVertexOutput input,
    Texture2D<float4> baseTexture)
{
    float4 source = baseTexture.Sample(
        materialSamplers[XRAY_R5_SAMPLER_CLAMP], input.uv) * input.color;
    if (frame.rendererSettings0.y != 0u)
    {
        source *= r5_soft_fade(frame, input.position.xy,
            depthTexture.Load(int3(input.position.xy, 0)), input.clipDepth);
    }
    clip(source.a - (0.01 / 255.0));
    // Only alpha is fogged, so R4 additive and multiplied particles are not.
    source.a *= input.fog * input.fog;
    return source;
}

float3 r5_reflected_color(R5TransparentVertexOutput input)
{
    // R4 samples these with smp_rtlinear, which reads the first mip only.
    SamplerState linearSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    switch ((input.drawFlags >> XRAY_R5_DRAW_VARIANT_SHIFT) & 3u)
    {
    case 1u: return reflectionWeapon.SampleLevel(linearSampler, input.reflection, 0.0).rgb;
    case 2u: return reflectionWindow.SampleLevel(linearSampler, input.reflection, 0.0).rgb;
    case 3u: return reflectionCone.SampleLevel(linearSampler, input.reflection, 0.0).rgb;
    }
    return environment0.SampleLevel(linearSampler, input.reflection, 0.0).rgb;
}

// lmape.ps.
float3 r5_lightmapped_light(R5FrameData frame, R5TransparentVertexOutput input,
    R5MaterialRecord material)
{
    SamplerState linearSampler = materialSamplers[XRAY_R5_SAMPLER_CLAMP];
    float4 baked = 0.0;
    if (material.lightTexture != XRAY_R5_INVALID_INDEX)
    {
        baked = materialTextures[NonUniformResourceIndex(
            material.lightTexture)].SampleLevel(linearSampler, input.lightmapUv, 0.0);
    }
    float hemi = materialTextures[NonUniformResourceIndex(
        material.lightmapTexture)].SampleLevel(linearSampler, input.lightmapUv, 0.0).a;
    return frame.forwardAmbientAndWater.rgb + baked.rgb +
        input.sunLight * baked.a + input.hemiLight * hemi;
}

// models_lfo_light_dot_weapons.ps: a mark at the center of the screen that
// covers 512 texels at 2160 lines and a HUD FOV of 0.3375.
float4 r5_shade_sight_dot(R5FrameData frame, float2 pixel,
    Texture2D<float4> baseTexture)
{
    float zoom = frame.forwardHemi.w;
    float hudFov = frame.forwardSun.w;
    if (zoom <= 0.0 || hudFov <= 0.0)
        return 0.0;
    float2 screen = frame.resolutionAndInvResolution.xy;
    float factor = screen.y / 2160.0 * (0.45 / hudFov) * 0.75;
    float2 corner = pixel - (screen - 512.0 * factor) * 0.5;
    int2 texel = int2((corner - 0.5) / factor + 0.5);
    uint2 size;
    baseTexture.GetDimensions(size.x, size.y);
    if (any(texel < 0) || any(texel >= int2(size)))
        return 0.0;
    return baseTexture.Load(int3(texel, 0)) * zoom;
}

float3 r5_pda_image(float2 uv)
{
    // R4 keeps this image in 8 bits.
    return saturate(pdaImage.SampleLevel(materialSamplers[0], uv, 0.0).rgb);
}

float r5_pda_random(float value)
{
    return frac(cos(value) * 343.42);
}

// pda_overlay.ps.
float4 r5_shade_pda_screen(R5FrameData frame, float2 uv)
{
    float time = frame.timeAndFrame.x;
    float3 image = r5_pda_image(uv);
    float grain = frac(sin(dot(uv, float2(12.0, 78.0) + time)) * 43758.0) * 0.25;
    [branch]
    if (frame.pdaScreen.y != 0.0 && uv.x - r5_pda_random(time) * grain <
        min(max(0.1, sin(4.0 * grain)), 0.4))
    {
        float3 disturbed = image * float3(
            r5_pda_image(uv + float2(-0.1, 0.4)).b *
                r5_pda_random(sin(time * 0.33)),
            r5_pda_image(uv + float2(-0.2, 0.3)).g *
                r5_pda_random(sin(time * 0.66)),
            r5_pda_image(uv + float2(-0.3, 0.2)).r *
                r5_pda_random(sin(time * 0.99))) +
            0.0255 * sin(time * 42.0);
        image = lerp(image, disturbed, frame.pdaScreen.y);
    }
    return float4(image, frame.pdaScreen.x) * frame.pdaScreen.z;
}

float4 r5_shade_surface(R5FrameData frame, R5TransparentVertexOutput input,
    R5MaterialRecord material, Texture2D<float4> baseTexture)
{
    uint kind = r5_transparent_kind(input.drawFlags);
    if (kind == R5_TRANSPARENT_SIGHT_DOT)
        return r5_shade_sight_dot(frame, input.position.xy, baseTexture);
    if (kind == R5_TRANSPARENT_PDA_SCREEN)
        return r5_shade_pda_screen(frame, input.uv);
    float4 source = baseTexture.Sample(materialSamplers[0], input.uv);
    // base_lplanes.ps.
    if (kind == R5_TRANSPARENT_LIGHT_PLANE)
        return float4(source.rgb, source.a * input.color.a);
    float fogSquared = input.fog * input.fog;
    // particle_hard.ps and particle_alphaonly.ps.
    if (kind == R5_TRANSPARENT_FADED_ALPHA)
        return source.a * input.color.a * fogSquared;
    if (kind == R5_TRANSPARENT_FADED)
    {
        source *= input.color.a;
        clip(source.a - (0.01 / 255.0));
        return float4(source.rgb, source.a * fogSquared);
    }
    // model_def_lq.ps, which ignores fog.
    if (kind == R5_TRANSPARENT_MODEL)
        return float4(source.rgb * input.color.rgb * 2.0, source.a);
    // vert.ps, model_env_lq.ps, and lmape.ps.
    float3 light = input.color.rgb;
    if (kind == R5_TRANSPARENT_LEVEL_REFLECTION)
        light = r5_lightmapped_light(frame, input, material);
    if (kind != R5_TRANSPARENT_LEVEL)
        source.rgb = lerp(r5_reflected_color(input), source.rgb, source.a);
    return float4(lerp(frame.fogColor.rgb, source.rgb * light * 2.0, input.fog),
        source.a * fogSquared);
}

struct R5TransparentOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_sceneColor float4 destinationFactor : SV_Target1;
};

R5TransparentOutput ps_transparent(R5TransparentVertexOutput input,
    bool frontFace : SV_IsFrontFace)
{
    R5FrameData frame = frameData[0];
    R5MaterialRecord material = materials[input.materialIndex];
    Texture2D<float4> baseTexture =
        materialTextures[NonUniformResourceIndex(material.baseTexture)];
    float4 source;
    uint kind = r5_transparent_kind(input.drawFlags);
    if (kind == R5_TRANSPARENT_PARTICLE)
        source = r5_shade_particle(frame, input, baseTexture);
    else if (r5_is_sprite(kind))
        source = baseTexture.Sample(materialSamplers[0], input.uv) * input.color;
    else
    {
        // R4 culls the back of a surface, but not of a particle. The derivatives
        // of the texture coordinates come from the triangle, so they stay valid.
        if (!frontFace)
            discard;
        source = r5_shade_surface(frame, input, material, baseTexture);
    }

    R5BlendOutput blended = r5_blend_output(input.drawFlags, source);
    R5TransparentOutput output;
    output.sceneColor = float4(blended.color, 0.0);
    output.destinationFactor = float4(blended.destinationFactor, 1.0);
    return output;
}
#endif

#ifdef XRAY_R5_COLOR_OUTPUT_mask
struct R5DistortionOutput
{
    XRAY_R5_COLOR_OUTPUT_mask float4 mask : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_mask float4 destinationFactor : SV_Target1;
};

// particle_distort.ps. Red and green move the image, blue adds blurred bloom.
R5DistortionOutput ps_distortion(R5TransparentVertexOutput input,
    bool frontFace : SV_IsFrontFace)
{
    bool particle =
        r5_transparent_kind(input.drawFlags) == R5_TRANSPARENT_PARTICLE;
    if (!frontFace && !particle)
        discard;
    float4 source = materialTextures[NonUniformResourceIndex(
        materials[input.materialIndex].baseTexture)].Sample(
            materialSamplers[0], input.uv);
    source.a *= dot(input.color.rgb, 0.33) * input.fog * input.fog;

    R5BlendOutput blended = r5_blend_output(input.drawFlags, source);
    R5DistortionOutput output;
    output.mask = float4(blended.color, 0.0);
    output.destinationFactor = float4(blended.destinationFactor, 1.0);
    return output;
}
#endif

// The lens flares, which R4 draws over the finished image without a depth test.
#if defined(XRAY_R5_COLOR_OUTPUT_sceneColor) && !defined(XRAY_R5_BINDING_depthTexture)
struct R5FlareOutput
{
    XRAY_R5_COLOR_OUTPUT_sceneColor float4 sceneColor : SV_Target0;
    XRAY_R5_DESTINATION_FACTOR_sceneColor float4 destinationFactor : SV_Target1;
};

R5FlareOutput ps_flare(R5TransparentVertexOutput input)
{
    float4 source = materialTextures[NonUniformResourceIndex(
        materials[input.materialIndex].baseTexture)].Sample(
            materialSamplers[0], input.uv) * input.color;
    R5BlendOutput blended = r5_blend_output(input.drawFlags, source);
    R5FlareOutput output;
    output.sceneColor = float4(blended.color, 0.0);
    output.destinationFactor = float4(blended.destinationFactor, 1.0);
    return output;
}
#endif
