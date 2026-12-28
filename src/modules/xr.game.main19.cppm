module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main19;
import std.compat;
export import xr.engine18;
export import xr.engine5;
export import xr.game.base10;
export import xr.game.base17;
export import xr.game.base21;
export import xr.game.base28;
export import xr.game.base41;
export import xr.game.common5;
export import xr.game.main18;
export import xr.game.main61;
import xr.core;
export extern "C++"
{
#include "xrGame/UIGameMP.h"
#include "xrGame/UIGameCTA.h"
#include "xrGame/game_cl_capture_the_artefact_captions_manager.h"
#include "xrGame/game_cl_capture_the_artefact.h"
#include "xrGame/UIGameDM.h"
#include "xrGame/ui/UISpawnWnd.h"
#include "xrGame/UIGameTDM.h"
#include "xrGame/UIGameAHunt.h"
#include "xrGame/ui/UISkinSelector.h"
#include "xrGame/ui/UIMapDesc.h"
}
