module;
#include "xrModules.h"
export module xr.r5;
import std.compat;
import xr.core;
export extern "C++"
{
#include "Layers/xrRender/SkeletonXVertRender.h"
#include "xrCPU_Pipe/ttapi.h"
#include "Layers/xrRender/cl_intersect.h"
#include "Layers/xrRender/xrRender_console.h"
}
