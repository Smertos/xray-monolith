module;
#include "xrModules.h"
export module xr.engine19;
import std.compat;
export import xr.engine6;
import xr.core;
export extern "C++"
{
#include "xrGame/Actor_Flags.h"
#include "xrGame/anticheat_dumpable_object.h"
#include "xrEngine/motion.h"
#include "xrEngine/ObjectAnimator.h"
}
