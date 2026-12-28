#pragma once
#ifdef XR_MODULE_UNIT
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <float.h>
#include <errno.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#else
// import std.compat provides the functions. A source includes stdio.h, math.h and
// so on itself where it needs a macro or a POSIX function of them.
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <float.h>
#include <errno.h>
#include <assert.h>
#include <alloca.h>
#include <strings.h>
#endif
