module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main16;
import std.compat;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.engine8;
export import xr.engine9;
export import xr.game.base10;
export import xr.game.base13;
export import xr.game.base17;
export import xr.game.base26;
export import xr.game.base41;
export import xr.game.base5;
import xr.core;
export extern "C++"
{
#include "xrGame/ui/KillMessageStruct.h"
#include "xrGame/ui/UIPdaKillMessage.h"
#include "xrGame/Torch.h"
#include "xrGame/flare.h"
#include "xrGame/ui/UIMoneyIndicator.h"
#include "xrGame/UIAchivementsIndicator.h"
}
