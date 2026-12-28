#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
import std.compat;
import xr.core;
import xr.game.base16;
import xr.game.main51;
#endif
#ifndef XR_MODULES
#include "StdAfx.h"
#include "state_arguments_functions.h"
#endif

namespace award_system
{
	//definitions of static members of functions_cf
} //namespace award_system

template <>
award_system::ge_function<float> award_system::functions_cf<float>::ge_instance{};
template <>
award_system::le_function<float> award_system::functions_cf<float>::le_instance{};

template <>
award_system::ge_function<u32> award_system::functions_cf<u32>::ge_instance{};
template <>
award_system::le_function<u32> award_system::functions_cf<u32>::le_instance{};
