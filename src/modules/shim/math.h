#pragma once
#define _GLIBCXX_INCLUDE_NEXT_C_HEADERS
#include_next <math.h>
#undef _GLIBCXX_INCLUDE_NEXT_C_HEADERS
#undef isfinite
#undef isnan
#undef isinf
#undef isnormal
#undef signbit
#undef fpclassify
#undef isgreater
#undef isless
#undef isunordered
#ifdef XR_CORE_MACROS
// xrCore has its own constants, as float.
#undef M_PI
#undef M_SQRT1_2
#endif
