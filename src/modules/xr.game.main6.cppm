module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/ode.h"
export module xr.game.main6;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base13;
export import xr.game.base3;
export import xr.game.base30;
export import xr.game.main7;
export import xr.physics3;
export import xr.third.fastdelegate;
export extern "C++"
{
#include "xrGame/Message_Filter.h"
#include "xrGame/DemoPlay_Control.h"
#include "xrGame/CustomRocket.h"
#include "xrGame/DemoInfo_Loader.h"
}
