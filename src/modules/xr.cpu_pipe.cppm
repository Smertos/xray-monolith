module;
#include "xrModules.h"
#include "macros/imgui.h"
#include <xmmintrin.h>
export module xr.cpu_pipe;
import std.compat;
export import xr.cdb2;
export import xr.core;
export import xr.engine2;
export import xr.engine5;
export import xr.engine6;
export import xr.r5;
export extern "C++"
{
#include "xrEngine/Properties.h"
#include "xrEngine/perlin.h"
#include "xrCPU_Pipe/StdAfx.h"
#include "xrEngine/EnnumerateVertices.h"
}
