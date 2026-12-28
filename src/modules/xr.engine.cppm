module;
#include "xrModules.h"
export module xr.engine;
import std.compat;
export import xr.cdb2;
export import xr.core;
export import xr.engine2;
export import xr.engine5;
export extern "C++"
{
#include "Include/R_light.h"
#include "Layers/xrRender/DetailFormat.h"
#include "Include/xrRender/RenderDetailModel.h"
#include "Layers/xrRender/IRenderDetailModel.h"
#include "Layers/xrRender/DetailModel.h"
#include "Layers/xrRender/DetailManager.h"
#include "xrEngine/x_ray.h"
#include "Include/xrRender/ApplicationRender.h"
}
