#ifndef XW_LOCALE_H
#define XW_LOCALE_H
#include <_xw.h>
#define LC_ALL 0
#define LC_COLLATE 1
#define LC_CTYPE 2
#define LC_MONETARY 3
#define LC_NUMERIC 4
#define LC_TIME 5
#define _ENABLE_PER_THREAD_LOCALE 1
#define _DISABLE_PER_THREAD_LOCALE 2
struct lconv {
  char *decimal_point, *thousands_sep, *grouping, *int_curr_symbol, *currency_symbol, *mon_decimal_point,
      *mon_thousands_sep, *mon_grouping, *positive_sign, *negative_sign;
  char int_frac_digits, frac_digits, p_cs_precedes, p_sep_by_space, n_cs_precedes, n_sep_by_space, p_sign_posn, n_sign_posn;
  wchar_t *_W_decimal_point, *_W_thousands_sep, *_W_int_curr_symbol, *_W_currency_symbol, *_W_mon_decimal_point,
      *_W_mon_thousands_sep, *_W_positive_sign, *_W_negative_sign;
};
XW_BEGIN
char* setlocale(int, const char*);
struct lconv* localeconv(void);
int _configthreadlocale(int);
_locale_t _create_locale(int, const char*);
void _free_locale(_locale_t);
_locale_t _get_current_locale(void);
/* POSIX per-thread locale subset (src/posix.c), used by DXC's WinAdapter.h */
typedef _locale_t locale_t;
#define LC_CTYPE_MASK (1 << LC_CTYPE)
#define LC_GLOBAL_LOCALE ((locale_t)-1)
locale_t newlocale(int, const char*, locale_t); locale_t uselocale(locale_t); void freelocale(locale_t);
XW_END
#endif
