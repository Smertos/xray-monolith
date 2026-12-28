#ifdef XR_MODULES
#include "xrModules.h"
#include "macros/imgui.h"
import std.compat;
import xr.cdb2;
import xr.core;
import xr.engine5;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#include "Render.h"
#endif

IRender_interface::~IRender_interface()
{
};

//ENGINE_API IRender_interface* Render = NULL;

// resources
IRender_Light::~IRender_Light()
{
	::Render->light_destroy(this);
}

IRender_Glow::~IRender_Glow()
{
	::Render->glow_destroy(this);
}
