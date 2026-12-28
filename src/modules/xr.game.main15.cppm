module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main15;
import std.compat;
export import xr.core;
export import xr.engine15;
export import xr.engine19;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.game.base24;
export import xr.game.base3;
export import xr.game.base41;
export extern "C++"
{
#include "xrGame/xr_dsa_signer.h"
#include "xrGame/mp_config_sections.h"
#include "xrGame/configs_dumper.h"
#include "xrGame/configs_common.h"
#include "xrGame/Spectator.h"
#include "xrGame/xr_dsa_verifyer.h"
#include "xrGame/configs_dump_verifyer.h"
}
