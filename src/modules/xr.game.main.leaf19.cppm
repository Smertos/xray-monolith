module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf19;
import std.compat;
export import xr.engine16;
export import xr.engine2;
export import xr.engine5;
export import xr.game.base24;
export import xr.game.base5;
export import xr.game.main42;
export import xr.game.main44;
export import xr.physics2;
export import xr.physics5;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/script_fvector.h"
#include "xrGame/physics_joint_scripted.h"
#include "xrGame/physics_element_scripted.h"
#include "xrGame/physics_world_scripted.h"
#include "xrGame/moving_object.h"
#include "xrGame/moving_object_inline.h"
#include "xrGame/moving_objects_impl.h"
}
