module;
#include "xrModules.h"
export module xr.third.vulkan;
import std.compat;
export extern "C++"
{
#include "3rd party/vulkan-headers/include/vulkan/vulkan.h"
#include "3rd party/volk/volk.h"
}
