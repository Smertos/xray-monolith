module;
#include "xrModules.h"
export module xr.r55;
import std.compat;
export import xr.engine.pure;
export import xr.r5.pure2;
export import xr.r5.pure3;
import xr.core;
export extern "C++"
{
#include "xrPhysics/IActivationShape.h"
#include "xrGame/physics_shell_animated.h"
#include "xrGame/ActivatingCharCollisionDelay.h"
#include "xrEngine/Fmesh.h"
#include "xrEngine/Platform/EnginePlatformMouse.h"
#include "Layers/xrRenderPC_R5/R5ShaderRuntime.h"
}
