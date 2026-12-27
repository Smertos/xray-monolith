#include <_xw.h>
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
XW_BEGIN XW_NORETURN void xw_assert_fail(const char*, const char*, int); XW_END
#define assert(e) ((e) ? (void)0 : xw_assert_fail(#e, __FILE__, __LINE__))
#endif
#if !defined(__cplusplus) && !defined(static_assert)
#define static_assert _Static_assert
#endif
