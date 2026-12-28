module;
#include "xrModules.h"
export module xr.game.main50;
import std.compat;
export import xr.core;
export import xr.game.base5;
export import xr.game.main15;
export import xr.third.fastdelegate;
export extern "C++"
{
#include "xrGame/base_client_classes.h"
#include "xrGame/script_ui_registrator.h"
#include "xrGame/gsc_dsigned_ltx.h"
#include "xrGame/screenshots_writer.h"
#include "xrGame/screenshots_common.h"
#include "xrGame/game_cl_mp_snd_messages.h"
}
