module;
#include "xrModules.h"
export module xr.engine20;
import std.compat;
export import xr.engine2;
export import xr.engine5;
export import xr.engine6;
import xr.core;
export extern "C++"
{
#include "xrEngine/PS_instance.h"
#include "xrGame/ParticlesObject.h"
#include "xrGame/ParticlesPlayer.h"
#include "xrPhysics/icollisiondamagereceiver.h"
}

#ifdef XR_COMMON_TEMPLATES
extern "C++"
{
template class std::vector<CPS_Instance*, xalloc<CPS_Instance*>>;
}
#endif
