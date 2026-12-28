module;
#include "xrModules.h"
export module xr.engine18;
import std.compat;
import xr.core;
export extern "C++"
{
#include "xrInputContract/InputCodes.h"
#include "xrGame/xr_level_controller.h"
#include "xrGame/ui/UIMessages.h"
#include "xrEngine/LightAnimLibrary.h"
}
