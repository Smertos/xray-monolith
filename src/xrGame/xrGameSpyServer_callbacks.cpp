#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.engine13;
import xr.game.base16;
import xr.game.base21;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#endif
#include "xrGameSpyServer.h"
#include "xrGameSpyServer_callbacks.h"
#ifndef XR_MODULES
#include "../xrEngine/IGame_Persistent.h"
#endif
