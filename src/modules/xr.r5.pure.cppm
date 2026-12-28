module;
#include "xrPrelude.h"
#include "macros/vulkan.h"
export module xr.r5.pure;
import std.compat;
export import xr.third.vulkan;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5DrawPacket.h"
#include "Layers/xrRenderPC_R5/R5DdsImage.h"
#include "Layers/xrRenderPC_R5/R5FrameEnvironment.h"
#include "Layers/xrRenderPC_R5/R5GameplayScene.h"
#include "Layers/xrRenderPC_R5/R5VulkanMemory.h"
#include "Layers/xrRenderPC_R5/R5CanonicalGeometryArena.h"
#include "Layers/xrRenderPC_R5/R5FrameRecipe.h"
#include "Layers/xrRenderPC_R5/R5FrameResources.h"
#include "Layers/xrRender/ScreenshotRequestQueue.h"
}
