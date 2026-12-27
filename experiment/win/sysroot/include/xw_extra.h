#ifndef XW_EXTRA_H
#define XW_EXTRA_H
#include <stdlib.h>
XW_INLINE int setenv(const char* n, const char* v, int o) { return !o && getenv(n) ? 0 : _putenv_s(n, v); }
XW_INLINE int unsetenv(const char* n) { return _putenv_s(n, ""); }
#endif
