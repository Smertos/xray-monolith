#!/usr/bin/env python3
"""Generate a ninja file that builds the Windows sysroot from LLVM sources and
sysroot/. usage: gen-runtimes.py SYSROOT_DIR LLVM_SRC OUT_DIR"""
import sys, os, glob
P, L, O = map(os.path.abspath, sys.argv[1:4]); V = "20"
os.makedirs(O + "/include/c++", exist_ok=True)
site = {"_LIBCPP_ABI_VERSION":1,"_LIBCPP_ABI_NAMESPACE":"__1","_LIBCPP_HAS_THREADS":1,"_LIBCPP_HAS_MONOTONIC_CLOCK":1,"_LIBCPP_HAS_TERMINAL":1,
 "_LIBCPP_HAS_MUSL_LIBC":0,"_LIBCPP_HAS_THREAD_API_PTHREAD":0,"_LIBCPP_HAS_THREAD_API_EXTERNAL":0,"_LIBCPP_HAS_THREAD_API_WIN32":1,"_LIBCPP_HAS_VENDOR_AVAILABILITY_ANNOTATIONS":0,
 "_LIBCPP_HAS_FILESYSTEM":1,"_LIBCPP_HAS_RANDOM_DEVICE":1,"_LIBCPP_HAS_LOCALIZATION":1,"_LIBCPP_HAS_UNICODE":1,"_LIBCPP_HAS_WIDE_CHARACTERS":1,"_LIBCPP_HAS_TIME_ZONE_DATABASE":0,
 "_LIBCPP_INSTRUMENTED_WITH_ASAN":0,"_LIBCPP_PSTL_BACKEND_STD_THREAD":1,"_LIBCPP_HARDENING_MODE_DEFAULT":2,"_LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS":None,"_LIBCXXABI_DISABLE_VISIBILITY_ANNOTATIONS":None,"_LIBCPP_NO_VCRUNTIME":None}
open(O+"/include/c++/__config_site","w").write("#ifndef XW_CONFIG_SITE\n#define XW_CONFIG_SITE\n"+"".join(f"#define {k}{'' if v is None else ' '+str(v)}\n" for k,v in site.items())+"#endif\n")
open(O+"/include/c++/__assertion_handler","w").write(open(L+"/libcxx/vendor/llvm/default_assertion_handler.in").read())
# LLVM patch 2: let portable engine code hide _WIN32 (it selects windows.h paths)
# while libc++ still sees Windows, through -DXW_WINDOWS.
def put(p,s):
    os.makedirs(os.path.dirname(p),exist_ok=True)
    if not os.path.exists(p) or open(p).read()!=s: open(p,"w").write(s)
for r,h in [("libcxx",x) for x in ("__config","__configuration/platform.h","__configuration/abi.h","__configuration/availability.h","__exception/exception_ptr.h","__chrono/formatter.h")]+[("libcxxabi",x) for x in ("cxxabi.h","__cxxabi_config.h")]:
    put(f"{O}/include/c++/{h}", open(f"{L}/{r}/include/{h}").read().replace("!defined(_WIN32)","!(defined(_WIN32) || defined(XW_WINDOWS))").replace("if defined(_WIN32)","if (defined(_WIN32) || defined(XW_WINDOWS))").replace("|| defined(_WIN32)","|| defined(_WIN32) || defined(XW_WINDOWS)"))
base = f"--target=x86_64-unknown-windows-gnu -U__MINGW32__ -U__MINGW64__ -mlong-double-64 -march=x86-64-v2 -O2 -g -gcodeview -nostdinc -fms-extensions -fseh-exceptions -fexceptions -ffunction-sections -fdata-sections"
RES = f"/usr/lib/llvm-{V}/lib/clang/{V}/include"
cinc = f"-isystem {RES} -isystem {P}/include"
cxxi = f"-nostdinc++ -isystem {O}/include/c++ -isystem {L}/libcxx/include -isystem {L}/libcxxabi/include {cinc}"
n = [f"""cc = clang-{V}
cxx = clang++-{V}
rule cc
  command = $cc {base} {cinc} $f -MD -MF $out.d -c $in -o $out
  depfile = $out.d
rule cxx
  command = $cxx {base} {cxxi} $f -MD -MF $out.d -c $in -o $out
  depfile = $out.d
rule lib
  command = rm -f $out && llvm-ar-{V} rcs $out $in
rule def
  command = llvm-dlltool-{V} -m i386:x86-64 -d $in -l $out"""]
libs = []
def lib(name, items):
    objs=[]
    for src, rule, f in items:
        o=f"{O}/obj/{name}/{os.path.basename(src)}.o"; objs.append(o); n.append(f"build {o}: {rule} {src}\n  f = {f}")
    n.append(f"build {O}/lib/{name}.lib: lib {' '.join(objs)}"); libs.append(f"{O}/lib/{name}.lib")
lib("xwcrt", [(f"{P}/src/{x}","cc","-Wall -Wextra") for x in ("crt0.c","posix.c","seh.c","mathx.c","setjmp.S")])
B=L+"/compiler-rt/lib/builtins/"
lib("builtins", [(B+x,"cc","-w -I"+B) for x in ("x86_64/chkstk.S muldc3.c mulsc3.c divdc3.c divsc3.c divti3.c modti3.c udivti3.c umodti3.c udivmodti4.c multi3.c mulodi4.c muloti4.c popcountdi2.c clzdi2.c ctzdi2.c cpu_model/x86.c fixunsdfti.c fixdfti.c fixsfti.c fixunssfti.c floattidf.c floattisf.c floatuntidf.c floatuntisf.c truncdfhf2.c truncsfhf2.c extendhfsf2.c").split()])
U=L+"/libunwind/"; uf=f"-I{U}include -D_LIBUNWIND_IS_NATIVE_ONLY '-D_malloca(n)=__builtin_alloca(n)' '-D_freea(p)=(void)(p)' -D_LIBUNWIND_DISABLE_VISIBILITY_ANNOTATIONS -w"
lib("unwind", [(U+"src/Unwind-seh.cpp","cxx",uf+" -fno-rtti -std=c++17"),(U+"src/libunwind.cpp","cxx",uf+" -fno-rtti -std=c++17"),(U+"src/UnwindLevel1.c","cc",uf),(U+"src/UnwindLevel1-gcc-ext.c","cc",uf)]+[(U+f"src/{x}.S","cc",uf) for x in ("UnwindRegistersRestore","UnwindRegistersSave")])
A=L+"/libcxxabi/src/"; af=f"-I{L}/libcxx/src -I{U}include -D_LIBCXXABI_BUILDING_LIBRARY -D_LIBCPP_BUILDING_LIBRARY -DLIBCXX_BUILDING_LIBCXXABI -std=c++23 -w"
lib("c++abi", [(A+x+".cpp","cxx",af) for x in "abort_message cxa_aux_runtime cxa_default_handlers cxa_demangle cxa_exception cxa_exception_storage cxa_guard cxa_handlers cxa_personality cxa_thread_atexit cxa_vector cxa_virtual fallback_malloc private_typeinfo stdlib_exception stdlib_new_delete stdlib_stdexcept stdlib_typeinfo".split()])
X=L+"/libcxx/src/"; xf=f"-I{X} -I{U}include -I{L}/libc -D_LIBCPP_BUILDING_LIBRARY -DLIBCXX_BUILDING_LIBCXXABI -DLIBC_NAMESPACE=__llvm_libc_common_utils -std=c++23 -w"
skip={"new.cpp","pstl"}
src=[s for s in sorted(glob.glob(X+"*.cpp")+glob.glob(X+"filesystem/*.cpp")+glob.glob(X+"ryu/*.cpp")+[X+"support/win32/"+w for w in ("locale_win32.cpp","support.cpp","thread_win32.cpp")])]
# LLVM patch 1: locale.cpp's Windows branches name only MSVC and MinGW
os.makedirs(O+"/patched",exist_ok=True)
t=open(X+"locale.cpp").read().replace("defined(_LIBCPP_MSVCRT) || defined(__MINGW32__)","defined(_LIBCPP_MSVCRT_LIKE)")
if not os.path.exists(O+"/patched/locale.cpp") or open(O+"/patched/locale.cpp").read()!=t: open(O+"/patched/locale.cpp","w").write(t)
src=[O+"/patched/locale.cpp" if s==X+"locale.cpp" else s for s in src]
lib("c++", [(s,"cxx",xf) for s in src if os.path.basename(s) not in skip and "libdispatch" not in s])
for d in sorted(glob.glob(P+"/def/*.def")):
    o=f"{O}/lib/{os.path.basename(d)[:-4]}.lib"; n.append(f"build {o}: def {d}"); libs.append(o)
n.append("build all: phony "+" ".join(libs)+"\ndefault all")
open(O+"/build.ninja","w").write("\n".join(n)+"\n")
