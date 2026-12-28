module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf10;
import std.compat;
export import xr.game.base10;
export import xr.game.base11;
export import xr.game.base13;
export import xr.game.base18;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base29;
export import xr.game.base40;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.base6;
export import xr.game.common6;
export import xr.xmlparser;
import xr.core;
export extern "C++"
{
#include "xrGame/WeaponFN2000.h"
#include "xrGame/WeaponAK74.h"
#include "xrGame/WeaponSVD.h"
#include "xrGame/WeaponSVU.h"
#include "xrGame/WeaponVal.h"
#include "xrGame/WeaponGroza.h"
#include "xrGame/UITeamState.h"
#include "xrGame/UIPlayerItem.h"
#include "xrGame/UIPanelsClassFactory.h"
#include "xrGame/UITeamPanels.h"
#include "xrGame/UITeamHeader.h"
#include "xrGame/ui/UIVoteStatusWnd.h"
}
