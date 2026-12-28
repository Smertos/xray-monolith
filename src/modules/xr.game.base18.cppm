module;
#include "xrModules.h"
export module xr.game.base18;
import std.compat;
export import xr.core;
export import xr.third.fastdelegate;
export extern "C++"
{
#include "xrNetServer/NET_Shared.h"
#include "xrNetServer/NET_Messages.h"
#include "xrNetServer/NET_Compressor.h"
#include "xrNetServer/NET_Common.h"
#include "xrNetServer/ip_filter.h"
#include "xrNetServer/NET_PlayersMonitor.h"
#include "xrNetServer/NET_Server.h"
#include "xrGame/string_table_defs.h"
#include "xrGame/operator_condition.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class COperatorConditionAbstract<unsigned int, bool>;
template void std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>::push_back(const COperatorConditionAbstract<unsigned int, bool>&);
template void std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>::reserve(size_type);
template std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>& std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>::operator=(const std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>&);
template  std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>::vector(const std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>&);
template  std::vector<COperatorConditionAbstract<unsigned int, bool>, xalloc<COperatorConditionAbstract<unsigned int, bool>>>::~vector();
}
#endif
