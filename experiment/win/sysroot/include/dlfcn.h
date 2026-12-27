#ifndef XW_DLFCN_H
#define XW_DLFCN_H
#include <_xw.h>
#define RTLD_LAZY 1
#define RTLD_NOW 2
#define RTLD_LOCAL 0
#define RTLD_GLOBAL 0x100
XW_BEGIN void* dlopen(const char*, int); void* dlsym(void*, const char*); int dlclose(void*); char* dlerror(void); XW_END
#endif
