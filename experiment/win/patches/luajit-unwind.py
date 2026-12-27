#!/usr/bin/env python3
"""luajit-unwind.py IN/lj_err.c OUT/lj_err.c : on Windows, raise Lua errors as C++ ABI
exceptions through libunwind's SEH bridge, exactly as LuaJIT does on Linux. C++
destructors between the error and the pcall then run."""
import sys
t=open(sys.argv[1]).read()
def r(a,b):
    global t; assert t.count(a)>=1,a; t=t.replace(a,b,1)
r("#if defined(__GNUC__) && !LJ_NO_UNWIND && !LJ_TARGET_WINDOWS","#if defined(__GNUC__) && !LJ_NO_UNWIND")
r("  uintptr_t p1, p2;\n","  uintptr_t p[6];  /* SEH layout of _Unwind_Exception */\n")
r("/* DWARF2 personality handler referenced from interpreter .eh_frame. */","static __thread void *win_cf;  /* establisher frame of the frame being handled */\n\n/* DWARF2 personality handler referenced from interpreter .eh_frame. */")
r("  cf = (void *)_Unwind_GetCFA(ctx);","  cf = win_cf;")
r("#if LJ_UNWIND_EXT\n#if LJ_TARGET_OSX","""typedef int (*PersonalityFn)(int, int, uint64_t, _Unwind_Exception *, _Unwind_Context *);
extern int _GCC_specific_handler(void *rec, void *cf, void *ctx, void *disp, PersonalityFn fn);
/* Referenced from the interpreter's .xdata. */
LJ_FUNCA int lj_err_unwind_win64(void *rec, void *cf, void *ctx, void *disp)
{
  win_cf = cf;
  return _GCC_specific_handler(rec, cf, ctx, disp, lj_err_unwind_dwarf);
}

#if LJ_UNWIND_EXT
#if LJ_TARGET_OSX""")
open(sys.argv[2],"w").write(t)
