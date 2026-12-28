module;
#include "xrPrelude.h"
#include "macros/vulkan.h"
export module xr.r5.pure3;
import std.compat;
export import xr.r5.pure;
export import xr.r5.pure2;
export import xr.third.vulkan;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5RenderGraphRendering.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphSynchronization.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphRuntime.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphVulkanLayout.h"
#include "Layers/xrRenderPC_R5/R5SavePicture.h"
#include "Layers/xrRenderPC_R5/R5SpotShadowAtlas.h"
#include "Layers/xrRenderPC_R5/R5SunCascades.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphExecution.h"
#include "Layers/xrRenderPC_R5/R5SampledImageStreaming.h"
#include "Layers/xrRenderPC_R5/R5VulkanCore.h"
#include "Layers/xrRenderPC_R5/R5ShaderCacheDirectory.h"
#include "Layers/xrRenderPC_R5/R5SurfaceContract.h"
}
