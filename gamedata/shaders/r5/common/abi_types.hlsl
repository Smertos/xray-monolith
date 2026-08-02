#ifndef XRAY_R5_ABI_TYPES_HLSL
#define XRAY_R5_ABI_TYPES_HLSL

#include "common/abi_version.hlsl"

static const uint XRAY_R5_INVALID_INDEX = 0xffffffffu;

struct R5FrameData
{
    row_major float4x4 viewProjection;
    row_major float4x4 previousViewProjection;
    float4 cameraPosition;
    float4 resolutionAndInvResolution;
    float4 timeAndFrame;
    float4 fogParameters;
    float4 fogColor;
    float4 windDirectionAndStrength;
    float4 environmentAmbient;
    float4 environmentHemi;
    float4 sunColor;
    float4 sunDirection;
    float4 displayParameters;
    uint4 rendererSettings0;
    uint4 rendererSettings1;
};

struct R5GeometryRecord
{
    uint positionOffsetBytes;
    uint normalOffsetBytes;
    uint uv0OffsetBytes;
    uint colorOffsetBytes;
    uint boneIndexOffsetBytes;
    uint boneWeightOffsetBytes;
    uint vertexStrideBytes;
    uint indexOffsetBytes;
    uint vertexCount;
    uint indexCount;
    uint vertexFormat;
    uint flags;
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
    uint materialIndex;
    uint skinPaletteOffset;
    uint flags;
    uint pad0;
};

struct R5DrawRecord
{
    uint geometryIndex;
    uint instanceIndex;
    uint materialIndex;
    uint firstIndex;
    uint indexCount;
    uint vertexOffset;
    uint familyIndex;
    uint flags;
};

struct R5MaterialRecord
{
    uint baseTexture;
    uint normalTexture;
    uint detailTexture;
    uint detailNormalTexture;
    uint lightmapTexture;
    uint emissiveTexture;
    uint environmentTexture;
    uint samplerIndex;
    uint terrainMaskTexture;
    uint terrainDetailTexture0;
    uint terrainDetailTexture1;
    uint terrainDetailTexture2;
    uint terrainDetailTexture3;
    uint terrainNormalTexture0;
    uint terrainNormalTexture1;
    uint terrainNormalTexture2;
    uint terrainNormalTexture3;
    uint terrainPad0;
    uint terrainPad1;
    uint terrainPad2;
    uint flags;
    uint alphaMode;
    float alphaReference;
    float detailScale;
    float parallaxHeight;
    float glossFactor;
    float hemiFactor;
    float emissiveFactor;
};

struct R5SkinMatrix
{
    float4 row0;
    float4 row1;
    float4 row2;
};

struct R5LightRecord
{
    float4 positionAndRange;
    float4 directionAndCone;
    float4 colorAndIntensity;
    uint type;
    uint shadowIndex;
    uint flags;
    uint pad0;
};

struct R5IndirectDraw
{
    uint vertexCount;
    uint instanceCount;
    uint firstVertex;
    uint firstInstance;
};

#endif
