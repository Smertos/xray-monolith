module;
#include "xrModules.h"
export module xr.xmlparser2;
import std.compat;
export import xr.core;
export import xr.xmlparser;
export extern "C++"
{
#include "xrXMLParser/stdafx.h"
}
