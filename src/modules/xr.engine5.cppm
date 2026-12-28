module;
#include "xrModules.h"
#include "macros/imgui.h"
export module xr.engine5;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine.pure;
export import xr.engine2;
export extern "C++"
{
#include "xrCDB/xr_collide_defs.h"
#include "xrCDB/ISpatial.h"
#include "xrEngine/vis_common.h"
#include "xrEngine/Render.h"
#include "xrEngine/IRenderable.h"
#include "xrEngine/ICollidable.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/IObjectPhysicsCollision.h"
#include "Include/xrRender/RenderVisual.h"
#include "xrEngine/xr_collide_form.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CObject*, xalloc<CObject*>>;
template class std::vector<ISpatial*, xalloc<ISpatial*>>;
}
#endif
