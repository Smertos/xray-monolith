module;
#include "xrModules.h"
export module xr.engine10;
import std.compat;
export import xr.engine2;
import xr.core;
export extern "C++"
{
#include "xrEngine/CameraDefs.h"
#include "xrEngine/CameraManager.h"
#include "xrEngine/Effector.h"
#include "xrEngine/EffectorPP.h"
}
