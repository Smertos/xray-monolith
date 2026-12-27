#ifndef XW_UCHAR_H
#define XW_UCHAR_H
#include <wchar.h>
#ifndef __cplusplus
typedef unsigned short char16_t; typedef unsigned int char32_t;
#endif
XW_BEGIN
size_t mbrtoc16(char16_t*, const char*, size_t, mbstate_t*); size_t c16rtomb(char*, char16_t, mbstate_t*);
size_t mbrtoc32(char32_t*, const char*, size_t, mbstate_t*); size_t c32rtomb(char*, char32_t, mbstate_t*);
XW_END
#endif
