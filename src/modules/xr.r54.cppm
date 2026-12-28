module;
#include "xrModules.h"
export module xr.r54;
import std.compat;
export import xr.cdb;
export import xr.cdb2;
export import xr.core;
export import xr.engine.pure;
export import xr.engine2;
export import xr.engine4;
export import xr.engine5;
export import xr.engine6;
export import xr.engine9;
export import xr.r5.pure;
export extern "C++"
{
#include "Layers/xrRenderPC_R5/R5RenderVisual.h"
#include "Layers/xrRenderPC_R5/R5RenderInterface.h"
#include "Layers/xrRenderPC_R5/R5RenderTarget.h"
#include "Layers/xrRenderPC_R5/R5Wallmarks.h"
#include "Layers/xrRenderPC_R5/R5WallmarkProjector.h"
#include "xrServerEntities/script_thread.h"
#include "xrServerEntities/script_thread_inline.h"
#include "xrEngine/xrTheora_Stream.h"
}
