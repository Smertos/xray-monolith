module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.server3;
import std.compat;
export import xr.game.base16;
export import xr.game.base5;
import xr.core;
import xr.third.lua;
export extern "C++"
{
#include "xrServerEntities/script_token_list.h"
#include "xrServerEntities/script_token_list_inline.h"
#include "xrServerEntities/script_ini_file.h"
#include "xrServerEntities/script_reader.h"
#include "xrServerEntities/script_net_packet.h"
#include "xrServerEntities/script_ini_file_inline.h"
}
