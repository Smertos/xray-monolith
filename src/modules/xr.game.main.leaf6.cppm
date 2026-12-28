module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
#include "macros/ode.h"
export module xr.game.main.leaf6;
import std.compat;
export import xr.engine10;
export import xr.game.main3;
export import xr.game.main9;
import xr.core;
export extern "C++"
{
#include "xrGame/ik_calculate_state.h"
#include "xrGame/ik_calculate_data.h"
#include "xrGame/ik_collide_data.h"
#include "xrGame/ik_foot_collider.h"
#include "xrGame/IKFoot.h"
#include "xrGame/ik_limb_state_predict.h"
#include "xrGame/EffectorBobbing.h"
#include "xrGame/EffectorFall.h"
#include "xrGame/EffectorShotX.h"
}
