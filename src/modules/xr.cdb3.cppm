module;
#include "xrModules.h"
#include "macros/opcode.h"
export module xr.cdb3;
import std.compat;
export import xr.core;
export import xr.opcode;
export extern "C++"
{
#include "xrCDB/StdAfx.h"
}
