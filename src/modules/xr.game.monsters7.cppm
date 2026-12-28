module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters7;
import std.compat;
export import xr.cdb;
export import xr.engine12;
export import xr.engine2;
export import xr.engine20;
export import xr.engine3;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base13;
export import xr.game.base14;
export import xr.game.base15;
export import xr.game.base2;
export import xr.game.base21;
export import xr.game.base22;
export import xr.game.base24;
export import xr.game.base25;
export import xr.game.base27;
export import xr.game.base28;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.base35;
export import xr.game.base38;
export import xr.game.base4;
export import xr.game.base41;
export import xr.game.main37;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/rats/ai_rat.h"
#include "xrGame/ai/monsters/rats/ai_rat_inline.h"
#include "xrGame/ai/monsters/rats/ai_rat_space.h"
#include "xrGame/ai/monsters/rats/ai_rat_impl.h"
#include "xrGame/rat_state_manager.h"
#include "xrGame/rat_state_manager_inline.h"
#include "xrGame/rat_state_base.h"
#include "xrGame/rat_state_base_inline.h"
#include "xrGame/rat_states.h"
#include "xrGame/cta_game_artefact.h"
#include "xrGame/artefact_activation.h"
#include "xrGame/cta_game_artefact_activation.h"
}
