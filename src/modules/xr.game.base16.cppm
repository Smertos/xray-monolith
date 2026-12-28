module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.base16;
import std.compat;
export import xr.cdb2;
export import xr.cdb4;
export import xr.engine5;
export import xr.engine9;
export import xr.physics;
export import xr.third.lua;
import xr.core;
export extern "C++"
{
#include "xrGame/StdAfx.h"
#include "xrServerEntities/pch_script.h"
}
