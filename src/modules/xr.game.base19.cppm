module;
#include "xrModules.h"
#include "macros/lua.h"
export module xr.game.base19;
import std.compat;
export import xr.game.base13;
export import xr.game.base18;
export import xr.game.base4;
export import xr.game.base5;
export import xr.third.lua;
import xr.core;
export extern "C++"
{
#include "xrServerEntities/script_storage_space.h"
#include "xrServerEntities/script_storage.h"
#include "xrServerEntities/script_storage_inline.h"
#include "xrServerEntities/script_engine_space.h"
#include "xrServerEntities/script_engine.h"
#include "xrServerEntities/script_engine_inline.h"
#include "xrGame/id_generator.h"
#include "xrGame/xrClientsPool.h"
#include "xrGame/vertex_allocator_fixed.h"
#include "xrGame/vertex_allocator_fixed_inline.h"
#include "xrGame/path_manager_generic.h"
#include "xrGame/path_manager_params.h"
#include "xrGame/path_manager_params_flooder.h"
#include "xrGame/path_manager_params_straight_line.h"
#include "xrGame/path_manager_params_nearest_vertex.h"
#include "xrGame/path_manager_params_game_level.h"
#include "xrGame/graph_engine_space.h"
#include "xrGame/operator_condition_inline.h"
#include "xrGame/condition_state.h"
#include "xrGame/condition_state_inline.h"
#include "xrGame/operator_abstract.h"
#include "xrGame/operator_abstract_inline.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class CConditionState<COperatorConditionAbstract<unsigned int, bool>>;
template class COperatorAbstract<COperatorConditionAbstract<unsigned int, bool>, unsigned short>;
}
#endif
