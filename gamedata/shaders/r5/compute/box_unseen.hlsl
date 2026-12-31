// The user declares frameData and farthestDepths, and includes compute/screen_cells.hlsl.
#ifndef XRAY_R5_BOX_UNSEEN_HLSL
#define XRAY_R5_BOX_UNSEEN_HLSL

// Whether no pixel can show the box of a draw: solid things hide it, or it lies beside the
// picture or between the centers of the pixels, where a GPU draws nothing.
bool r5_box_unseen(R5DrawBox box)
{
    if (box.extent.x < 0.0)
        return false;
    // The vertices have other rounding errors.
    float3 extent = box.extent.xyz + 0.01;
    float4x4 viewProjection = frameData[0].viewProjection;
    float2 low = 1e9;
    float2 high = -1e9;
    float nearest = 1.0;
    [loop]
    for (uint corner = 0u; corner < 8u; ++corner)
    {
        float3 side = float3((corner & 1u) != 0u ? 1.0 : -1.0, (corner & 2u) != 0u ? 1.0 : -1.0,
            (corner & 4u) != 0u ? 1.0 : -1.0);
        float4 clip = mul(viewProjection, float4(box.center.xyz + side * extent, 1.0));
        if (clip.w < 0.1)
            return false;
        float3 place = clip.xyz / clip.w;
        low = min(low, place.xy);
        high = max(high, place.xy);
        nearest = min(nearest, place.z);
    }
    nearest -= 0.000001;
    uint2 resolution = uint2(frameData[0].resolutionAndInvResolution.xy);
    float2 last = float2(resolution) - 1.0;
    low = (low * 0.5 + 0.5) * float2(resolution);
    high = (high * 0.5 + 0.5) * float2(resolution);
    // The first and the last pixel whose center is in the box. A GPU rounds the corners of
    // triangles by less than 0.01 pixels.
    if (any(max(ceil(low - 0.51), 0.0) > min(floor(high - 0.49), last)))
        return true;
    // The pixels that the box touches, and one more on each side.
    float2 size = float2(r5_cell_size(resolution));
    uint2 first = uint2(clamp(low - 1.0, 0.0, last) / size);
    uint2 end = uint2(clamp(high + 1.0, 0.0, last) / size);
    uint start = 0u;
    uint row = R5_CELLS.x;
    // Large boxes look at blocks of 8x8 cells, and the largest ones count as visible.
    if (any(end - first >= 8u))
    {
        first /= 8u;
        end /= 8u;
        start = R5_CELLS.x * R5_CELLS.y;
        row = R5_CELLS.x / 8u;
        if (any(end - first >= 8u))
            return false;
    }
    [loop]
    for (uint y = first.y; y <= end.y; ++y)
    {
        [loop]
        for (uint x = first.x; x <= end.x; ++x)
        {
            if (farthestDepths[start + y * row + x] >= nearest)
                return false;
        }
    }
    return true;
}

#endif
