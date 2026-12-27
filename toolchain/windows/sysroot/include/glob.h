#ifndef XW_GLOB_H
#define XW_GLOB_H
#include <_xw.h>
/* wildcards in the last path component only */
typedef struct { size_t gl_pathc; char** gl_pathv; size_t gl_offs; } glob_t;
#define GLOB_PERIOD 0x80
#define GLOB_NOMATCH 3
#define GLOB_NOSPACE 1
XW_BEGIN int glob(const char*, int, int (*)(const char*, int), glob_t*); void globfree(glob_t*); XW_END
#endif
