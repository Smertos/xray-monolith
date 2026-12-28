module;
#include "xrModules.h"
export module xr.third.fastdelegate;
import std.compat;
export extern "C++"
{
#include "3rd party/fastdelegate/fastdelegate.h"
}
