module;
#include "xrModules.h"
#include <immintrin.h>
export module xr.third.imgui;
import std.compat;
export extern "C++"
{
#include "3rd party/imgui/imgui.h"
#include "3rd party/imgui/imgui_internal.h"
#include "3rd party/imgui/IconsFontAwesome6.h"
}
