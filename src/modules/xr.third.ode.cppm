module;
#include "xrModules.h"
#include <immintrin.h>
export module xr.third.ode;
import std.compat;
export extern "C++"
{
#include "3rd party/ode/include/ode/ode.h"
#include "3rd party/ode/include/ode/odemath.h"
#include "3rd party/ode/include/ode/rotation.h"
#include "3rd party/ode/include/ode/matrix.h"
#include "3rd party/ode/ode/src/objects.h"
#include "3rd party/ode/ode/src/joint.h"
#include "3rd party/ode/ode/src/collision_kernel.h"
#include "3rd party/ode/ode/src/collision_std.h"
#include "3rd party/ode/ode/src/util.h"
}
