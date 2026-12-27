# source me: common flags. XW=prototype dir, RT=gen-runtimes output, L=llvm source
V=20; : "${XW:=$HOME/w/proto}" "${RT:=$HOME/w/rt}" "${L:=$HOME/w/llvm}"
RES=/usr/lib/llvm-$V/lib/clang/$V/include
XWT="--target=x86_64-unknown-windows-gnu -U__MINGW32__ -U__MINGW64__ -mlong-double-64 -march=x86-64-v2 -nostdinc -fms-extensions -fseh-exceptions -fexceptions -ffunction-sections -fdata-sections -gline-tables-only -gcodeview"
XWC="$XWT -isystem $RES -isystem $XW/sysroot/include"
XWCXX="$XWT -nostdinc++ -isystem $RT/include/c++ -isystem $L/libcxx/include -isystem $L/libcxxabi/include -isystem $RES -isystem $XW/sysroot/include"
xwcc() { clang-$V $XWC "$@"; }
xwcxx() { clang++-$V $XWCXX "$@"; }
# xwlink OUT.exe objs/libs...  : /nodefaultlib and only our libs on the line
xwlink() { local o=$1; shift; lld-link-$V /nologo /out:$o /machine:x64 /subsystem:console /entry:mainCRTStartup /nodefaultlib /debug /pdb:${o%.exe}.pdb /map:${o%.exe}.map /opt:ref /lldmingw "$@" $RT/lib/{xwcrt,c++,c++abi,unwind,builtins,ucrtbase,kernel32}.lib; }
