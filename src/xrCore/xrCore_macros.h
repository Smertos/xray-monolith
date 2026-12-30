#pragma once
// The macros of xrCore. This header declares nothing, so a file that gets xrCore's
// types and functions in another way, such as a module, can still include it.

#define IC inline
#define ICF __forceinline // !!! this should be used only in critical places found by PROFILER
#define ICN __declspec (noinline)

#define UNUSED(...) (void)(__VA_ARGS__)

#define XRCORE_API

#include "xrDebug_macros.h"
