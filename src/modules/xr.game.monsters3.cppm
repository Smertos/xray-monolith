module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.monsters3;
import std.compat;
export import xr.cdb;
export import xr.engine3;
export import xr.engine5;
export import xr.engine6;
export import xr.game.base2;
export import xr.game.base24;
export import xr.game.base37;
export import xr.game.base41;
export import xr.game.base5;
export import xr.game.common10;
export import xr.game.common8;
export import xr.game.main.leaf11;
import xr.core;
export extern "C++"
{
#include "xrGame/ai/monsters/controlled_actor.h"
#include "xrGame/ai/monsters/controller/controller.h"
#include "xrGame/ai/monsters/controlled_entity.h"
#include "xrGame/ai/monsters/controlled_entity_inline.h"
#include "xrGame/ai/monsters/boar/boar.h"
#include "xrGame/ai/monsters/pseudogigant/pseudo_gigant.h"
#include "xrGame/ai/monsters/tushkano/tushkano.h"
}
