// A module can export only functions with external linkage. libc++'s std module
// exports these and more, so import std needs our headers to compile here.
module;
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
export module module_exports;

export using ::isalpha;
export using ::acosl;
export using ::snprintf;
export using ::strtold;
export using ::strdup;
export using ::gmtime;
export using ::swprintf;
