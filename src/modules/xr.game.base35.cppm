module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.base35;
import std.compat;
export import xr.cdb;
export import xr.engine2;
export import xr.engine3;
export import xr.engine5;
export import xr.engine7;
export import xr.game.base2;
export import xr.game.base29;
export import xr.game.base3;
export import xr.game.common;
import xr.core;
export extern "C++"
{
#include "xrGame/restricted_object.h"
#include "xrGame/script_entity.h"
#include "xrGame/script_entity_inline.h"
#include "xrGame/memory_manager.h"
#include "xrGame/trajectories.h"
#include "xrGame/visual_memory_manager.h"
#include "xrGame/visual_memory_manager_inline.h"
#include "xrGame/detail_path_manager_space.h"
#include "xrGame/script_object.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<DetailPathManager::STravelPathPoint, xalloc<DetailPathManager::STravelPathPoint>>;
}
#endif
