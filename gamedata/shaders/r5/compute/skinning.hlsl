// Moves the vertices of characters, weapons, and other animated models with their
// bones, as skin.h of R4 does. All passes then draw them like static geometry.
#include "common/abi_types.hlsl"
#include "common/transforms.hlsl"
#include "common/vertex_pulling.hlsl"

XRAY_R5_BINDING_skinBatches StructuredBuffer<R5SkinBatch> skinBatches;
XRAY_R5_BINDING_skins StructuredBuffer<R5SkinMatrix> skins;

// R5GpuSkinnedVertex.
struct R5SkinSourceVertex
{
    uint position[3];
    uint uv[2];
    // 10 bits for each axis.
    uint normal;
    uint tangent;
    uint binormal;
    // 8 bits for each bone.
    uint bones;
    uint weights;
};

// R5CanonicalVertex.
struct R5SkinTargetVertex
{
    uint4 positionAndRigidity;
    uint4 uvNormalAndTangent;
    uint4 uv1BinormalAndHemi;
};

// The part of it that shadow maps read.
struct R5SkinTargetCaster
{
    uint4 positionAndRigidity;
    uint2 uv;
};

typedef vk::BufferPointer<R5SkinSourceVertex, 4> R5SkinSourcePointer;
typedef vk::BufferPointer<R5SkinTargetVertex, 16> R5SkinTargetPointer;
typedef vk::BufferPointer<R5SkinTargetCaster, 16> R5SkinTargetCasterPointer;

float3 r5_unpack_direction10(uint packed)
{
    return float3(packed & 0x3ffu, (packed >> 10u) & 0x3ffu, (packed >> 20u) & 0x3ffu) *
        (2.0 / 1023.0) - 1.0;
}

uint r5_pack_direction(float3 direction)
{
    uint3 packed = uint3(saturate(direction * 0.5 + 0.5) * 255.0 + 0.5);
    return packed.x | (packed.y << 8u) | (packed.z << 16u);
}

// A hidden bone has no size, and then no direction either.
float3 r5_skinned_direction(R5SkinMatrix skin, uint packed, float3 fallback)
{
    float3 direction = r5_skin_direction(skin, r5_unpack_direction10(packed));
    float lengthSquared = dot(direction, direction);
    return lengthSquared > 1e-12 ? direction * rsqrt(lengthSquared) : fallback;
}

[numthreads(64, 1, 1)]
void cs_skinning(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    R5SkinBatch batch = skinBatches[group.x];
    if (thread >= batch.vertexCount)
        return;
    R5SkinSourceVertex source =
        R5SkinSourcePointer(batch.sourceAddress + uint64_t(thread) * 40u).Get();

    // The fourth weight is the rest up to 1, as in R4. It can be negative.
    int3 weights = int3(source.weights & 0xffu, (source.weights >> 8u) & 0xffu,
        (source.weights >> 16u) & 0xffu);
    int4 allWeights = int4(weights, 255 - weights.x - weights.y - weights.z);
    R5SkinMatrix skin = (R5SkinMatrix)0;
    [unroll]
    for (uint influence = 0u; influence != 4u; ++influence)
    {
        if (allWeights[influence] == 0)
            continue;
        float weight = float(allWeights[influence]) / 255.0;
        R5SkinMatrix bone =
            skins[batch.firstBone + ((source.bones >> (influence * 8u)) & 0xffu)];
        skin.row0 += bone.row0 * weight;
        skin.row1 += bone.row1 * weight;
        skin.row2 += bone.row2 * weight;
    }

    float3 position = r5_skin_position(skin,
        asfloat(uint3(source.position[0], source.position[1], source.position[2])));
    uint2 uv = uint2(source.uv[0], source.uv[1]);
    uint64_t targetAddress = batch.targetAddress + uint64_t(thread) * 48u;
    [branch]
    if (batch.shadowOnly != 0u)
    {
        R5SkinTargetCasterPointer caster = R5SkinTargetCasterPointer(targetAddress);
        caster.Get().positionAndRigidity = uint4(asuint(position), 0u);
        caster.Get().uv = uv;
        return;
    }
    R5SkinTargetVertex target;
    // The baked hemisphere is full, and the values of vegetation and LODs are neutral.
    target.positionAndRigidity = uint4(asuint(position), 0u);
    target.uvNormalAndTangent = uint4(uv, 0xff000000u |
        r5_pack_direction(r5_skinned_direction(skin, source.normal, float3(0.0, 1.0, 0.0))),
        r5_pack_direction(r5_skinned_direction(skin, source.tangent, 0.0)));
    target.uv1BinormalAndHemi = uint4(uv,
        0xff000000u | r5_pack_direction(r5_skinned_direction(skin, source.binormal, 0.0)),
        asuint(1.0));
    R5SkinTargetPointer(targetAddress).Get() = target;
}
