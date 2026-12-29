#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;

// Moves the shadow maps that this frame draws again to the far plane. Six
// vertices for each map; the others collapse outside the view.
float4 vs_clear_tiles(uint vertex : SV_VertexID) : SV_Position
{
    uint shadow = vertex / 6u;
    // Two steps, because || of HLSL 2016 also reads a record that does not exist.
    if (shadow >= frameData[0].rendererSettings1.w)
        return float4(2.0, 2.0, 2.0, 1.0);
    if (localShadows[shadow].axisAndTexel.w <= 0.0)
        return float4(2.0, 2.0, 2.0, 1.0);
    if (!r5_draws_shadow_view(shadowViews[localShadows[shadow].stateIndex]))
        return float4(2.0, 2.0, 2.0, 1.0);
    uint corner = vertex % 6u;
    corner = corner < 3u ? corner : 6u - corner;
    float2 position = float2(corner & 1u, corner >> 1u) * 2.0 - 1.0;
    float4 transform = localShadows[shadow].atlasTransform;
    return float4(position * transform.xy + transform.zw, 1.0, 1.0);
}
