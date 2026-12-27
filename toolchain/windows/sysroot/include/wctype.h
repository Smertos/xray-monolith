#ifndef XW_WCTYPE_H
#define XW_WCTYPE_H
#include <_xw.h>
#include <ctype.h>
typedef const wchar_t* wctrans_t;
#ifndef WEOF
#define WEOF ((wint_t)0xFFFF)
#endif
XW_BEGIN
#define XW_W(n) int n(wint_t); int _##n##_l(wint_t, _locale_t);
XW_W(iswalnum) XW_W(iswalpha) XW_W(iswblank) XW_W(iswcntrl) XW_W(iswdigit) XW_W(iswgraph) XW_W(iswlower)
XW_W(iswprint) XW_W(iswpunct) XW_W(iswspace) XW_W(iswupper) XW_W(iswxdigit)
#undef XW_W
wint_t towlower(wint_t); wint_t towupper(wint_t);
wint_t _towlower_l(wint_t, _locale_t); wint_t _towupper_l(wint_t, _locale_t);
int iswctype(wint_t, wctype_t); int _iswctype_l(wint_t, wctype_t, _locale_t);
wctype_t wctype(const char*); wctrans_t wctrans(const char*); wint_t towctrans(wint_t, wctrans_t);
XW_END
#endif
