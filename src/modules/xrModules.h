#pragma once
// What each module unit and each importing source includes: no declaration of ours.
#include "xrPrelude.h"
// xrCore replaces these macros of the C headers.
#undef M_PI
#undef M_SQRT1_2
#undef PI
#undef abs
#undef min
#undef max
#undef _MIN
#undef _MAX
#define XR_CORE_MACROS
#include "macros/xr.h"
