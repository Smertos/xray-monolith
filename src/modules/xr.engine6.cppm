module;
#include "xrModules.h"
export module xr.engine6;
import std.compat;
export import xr.engine5;
import xr.core;
export extern "C++"
{
#include "xrEngine/bone.h"
#include "Include/xrRender/Kinematics.h"
}
