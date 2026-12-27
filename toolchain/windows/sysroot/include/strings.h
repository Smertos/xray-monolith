#ifndef XW_STRINGS_H
#define XW_STRINGS_H
#include <_xw.h>
XW_BEGIN
int _stricmp(const char*, const char*);
int _strnicmp(const char*, const char*, size_t);
XW_INLINE int strcasecmp(const char* a, const char* b) { return _stricmp(a, b); }
XW_INLINE int strncasecmp(const char* a, const char* b, size_t n) { return _strnicmp(a, b, n); }
XW_END
#endif
