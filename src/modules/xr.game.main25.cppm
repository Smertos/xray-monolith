module;
#include "xrModules.h"
#include "macros/imgui.h"
#include "macros/lua.h"
export module xr.game.main25;
import std.compat;
export import xr.game.base19;
export import xr.game.base21;
export import xr.game.base5;
export import xr.game.main24;
import xr.core;
export extern "C++"
{
#include "xrGame/action_planner.h"
#include "xrGame/action_planner_inline.h"
#include "xrGame/action_planner_script.h"
#include "xrGame/action_planner_script_inline.h"
#include "xrGame/action_planner_action.h"
#include "xrGame/action_planner_action_inline.h"
#include "xrGame/action_planner_action_script.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class CActionBase<CScriptGameObject>;
template class CPropertyEvaluator<CScriptGameObject>;
template class CActionPlanner<CScriptGameObject>;
template class CActionPlannerAction<CScriptGameObject>;
}
#endif
