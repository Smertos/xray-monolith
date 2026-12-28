module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.engine11;
import std.compat;
export import xr.engine10;
export import xr.engine2;
export import xr.engine5;
import xr.core;
export extern "C++"
{
#include "xrEngine/CameraBase.h"
#include "xrGame/CameraFirstEye.h"
#include "xrGame/cameralook.h"
}
