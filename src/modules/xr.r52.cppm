module;
#include "xrModules.h"
export module xr.r52;
import std.compat;
export import xr.engine;
export import xr.engine.pure;
export import xr.engine2;
export import xr.engine8;
export import xr.engine9;
export import xr.r5.pure;
import xr.core;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5RenderDeviceRender.h"
#include "Layers/xrRenderPC_R5/R5UIShader.h"
#include "Layers/xrRenderPC_R5/R5RenderFactory.h"
#include "Layers/xrRenderPC_R5/R5RenderGraphVfs.h"
#include "Layers/xrRenderPC_R5/R5UIState.h"
#include "Layers/xrRenderPC_R5/R5UIRender.h"
#include "Layers/xrRenderPC_R5/R5GeometryOptimization.h"
#include "Layers/xrRenderPC_R5/R5WorldQueue.h"
#include "Layers/xrRenderPC_R5/R5MaterialRecipes.h"
#include "Layers/xrRenderPC_R5/R5OrderedDraws.h"
#include "Layers/xrRenderPC_R5/R5ApplicationRender.h"
#include "Layers/xrRenderPC_R5/R5FontRender.h"
}
