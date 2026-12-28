module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.game.main.leaf3;
import std.compat;
export import xr.engine3;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base36;
export import xr.game.base5;
export import xr.physics3;
import xr.core;
export extern "C++"
{
#include "xrGame/ZoneVisual.h"
#include "xrGame/HairsZone.h"
#include "xrGame/AmebaZone.h"
#include "xrGame/BoneProtections.h"
#include "xrGame/member_corpse.h"
#include "xrServerEntities/script_fcolor.h"
}
