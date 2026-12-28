module;
#include "xrModules.h"
export module xr.game.main.leaf22;
import std.compat;
export import xr.engine10;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrServerEntities/script_flags.h"
#include "xrGame/script_monster_hit_info.h"
#include "xrGame/script_sound_info.h"
#include "xrGame/script_effector.h"
#include "xrGame/script_effector_inline.h"
#include "xrGame/script_lanim.h"
#include "xrGame/script_imgui.h"
#include "xrGame/script_effector_wrapper.h"
#include "xrGame/script_effector_wrapper_inline.h"
}
