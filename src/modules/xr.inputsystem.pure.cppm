module;
#include "xrPrelude.h"
export module xr.inputsystem.pure;
import std.compat;
export import xr.engine.pure;
export extern "C++"
{
#include "xrInputSystem/InputSystem.h"
#include "xrInputSystem/InputDispatcher.h"
}
