module;
#include "xrModules.h"
export module xr.engine24;
import std.compat;
export import xr.core;
export extern "C++"
{
#include "xrServerEntities/xrMessages.h"
#include "xrGame/ai_space.h"
#include "xrGame/mixed_delegate_unique_tags.h"
#include "xrGame/secure_messaging.h"
#include "xrGame/traffic_optimization.h"
#include "xrServerEntities/InfoPortionDefs.h"
#include "xrEngine/xrLevel.h"
}
