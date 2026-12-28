module;
#include "xrModules.h"
export module xr.r56;
import std.compat;
export import xr.core;
export import xr.engine2;
export import xr.engine23;
export import xr.engine5;
export import xr.engine6;
export import xr.engine7;
export import xr.r5.pure;
export import xr.r54;
export import xr.r55;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5SkyEffects.h"
#include "Layers/xrRenderPC_R5/R5StaticVisits.h"
#include "Layers/xrRenderPC_R5/R5SkeletalVisual.h"
#include "Layers/xrRenderPC_R5/R5TextureRetention.h"
#include "Layers/xrRenderPC_R5/R5StatsRender.h"
#include "xrEngine/line_editor.h"
#include "xrEngine/edit_actions.h"
}
