module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.engine21;
import std.compat;
export import xr.cdb;
export import xr.cpu_pipe;
export import xr.engine18;
export import xr.engine2;
export import xr.engine4;
export import xr.engine5;
export import xr.third.imgui;
export import xr.third.lua;
import xr.core;
export extern "C++"
{
#include "xrEngine/ai_script_space.h"
#include "xrEngine/ai_script_lua_space.h"
#include "xrEngine/ai_script_lua_extension.h"
#include "xrEngine/Rain.h"
#include "xrEngine/xrHemisphere.h"
#include "xrEngine/imgui_helper.h"
#include "xrEngine/cf_dynamic_mesh.h"
}
