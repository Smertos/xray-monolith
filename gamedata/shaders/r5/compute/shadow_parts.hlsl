// Finds which part of a lamp's shadow map the picture reads, for the maps that are drawn
// only in part. Works on the boxes around the cells of the picture, so the part is never
// too small.
#define XRAY_R5_SHADOW_PARTS
#include "compute/shadow_view_search.hlsl"
