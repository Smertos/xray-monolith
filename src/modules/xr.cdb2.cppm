module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.cdb2;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export import xr.engine2;
export extern "C++"
{
#include "xrEngine/LegacyD3D9Formats.h"
#include "xrEngine/EventAPI.h"
#include "xrCPU_Pipe/xrCPU_Pipe.h"
#include "xrEngine/xrSheduler.h"
#include "xrEngine/Engine.h"
#include "xrEngine/defines.h"
#include "xrCDB/xrXRC.h"
#include "xrEngine/stdafx.h"
}
