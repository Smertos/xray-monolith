#ifndef XW_CTYPE_H
#define XW_CTYPE_H
#include <_xw.h>
#define _UPPER 0x01
#define _LOWER 0x02
#define _DIGIT 0x04
#define _SPACE 0x08
#define _PUNCT 0x10
#define _CONTROL 0x20
#define _BLANK 0x40
#define _HEX 0x80
#define _LEADBYTE 0x8000
#define _ALPHA (0x0100 | _UPPER | _LOWER)
XW_BEGIN
#define XW_C(n) int n(int); int _##n##_l(int, _locale_t);
XW_C(isalnum) XW_C(isalpha) XW_C(isblank) XW_C(iscntrl) XW_C(isdigit) XW_C(isgraph) XW_C(islower)
XW_C(isprint) XW_C(ispunct) XW_C(isspace) XW_C(isupper) XW_C(isxdigit) XW_C(tolower) XW_C(toupper)
#undef XW_C
const unsigned short* __pctype_func(void);
XW_INLINE int isascii(int c) { return (unsigned)c < 128; }
XW_END
#endif
