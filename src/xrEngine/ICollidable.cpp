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
#include "../xrCDB/ISpatial.h"
#include "ICollidable.h"
#include "xr_collide_form.h"
#endif

ICollidable::ICollidable()
{
	collidable.model = NULL;
	ISpatial* self = fast_dynamic_cast<ISpatial*>(this);
	if (self) self->spatial.type |= STYPE_COLLIDEABLE;
};

ICollidable::~ICollidable()
{
	xr_delete(collidable.model);
};
