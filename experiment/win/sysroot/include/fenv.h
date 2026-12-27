#ifndef XW_FENV_H
#define XW_FENV_H
#include <_xw.h>
typedef unsigned long fexcept_t;
typedef struct { unsigned long _Fe_ctl, _Fe_stat; } fenv_t;
#define FE_INEXACT 1
#define FE_UNDERFLOW 2
#define FE_OVERFLOW 4
#define FE_DIVBYZERO 8
#define FE_INVALID 16
#define FE_ALL_EXCEPT 31
#define FE_TONEAREST 0
#define FE_DOWNWARD 0x100
#define FE_UPWARD 0x200
#define FE_TOWARDZERO 0x300
XW_BEGIN
int fegetround(void); int fesetround(int); int fegetenv(fenv_t*); int fesetenv(const fenv_t*); int feholdexcept(fenv_t*);
int feclearexcept(int); int feraiseexcept(int); int fetestexcept(int); int feupdateenv(const fenv_t*);
int fegetexceptflag(fexcept_t*, int); int fesetexceptflag(const fexcept_t*, int);
extern const fenv_t xw_fe_dfl_env;
XW_END
#define FE_DFL_ENV (&xw_fe_dfl_env)
#endif
