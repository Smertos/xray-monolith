#include "common/abi_types.hlsl"

XRAY_R5_BINDING_frameData StructuredBuffer<R5FrameData> frameData;
XRAY_R5_BINDING_localShadows StructuredBuffer<R5LocalShadowRecord> localShadows;
#ifdef XRAY_R5_BINDING_levelDepth
XRAY_R5_BINDING_shadowViews StructuredBuffer<R5ShadowViewState> shadowViews;
XRAY_R5_BINDING_levelDepth Texture2D<float> levelDepth;
#endif

// Covers the shadow maps that this frame draws again, at the far plane. Six
// vertices for each map; the others collapse outside the view.
float4 vs_clear_tiles(uint vertex : SV_VertexID) : SV_Position
{
    uint shadow = vertex / 6u;
    // Two steps, because || of HLSL 2016 also reads a record that does not exist.
    if (shadow >= frameData[0].rendererSettings1.w)
        return float4(2.0, 2.0, 2.0, 1.0);
    if (localShadows[shadow].axisAndTexel.w <= 0.0)
        return float4(2.0, 2.0, 2.0, 1.0);
#ifdef XRAY_R5_BINDING_levelDepth
    if (!r5_draws_shadow_view(shadowViews[localShadows[shadow].stateIndex]))
#else
    if (!r5_draws_level_shadow(localShadows[shadow].redraw))
#endif
        return float4(2.0, 2.0, 2.0, 1.0);
    uint corner = vertex % 6u;
    corner = corner < 3u ? corner : 6u - corner;
    float2 position = (float2(corner & 1u, corner >> 1u) * 2.0 - 1.0) *
        localShadows[shadow].readShare;
    float4 transform = localShadows[shadow].atlasTransform;
    return float4(position * transform.xy + transform.zw, 1.0, 1.0);
}

#ifdef XRAY_R5_BINDING_levelDepth
// Starts a map with the shadows of the level, which has the same place in its image.
float ps_copy_level(float4 position : SV_Position) : SV_Depth
{
    return levelDepth.Load(int3(position.xy, 0));
}
#endif
