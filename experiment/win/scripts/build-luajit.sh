#!/bin/bash
# build-luajit.sh LUAJIT_SRC OUT : vendored LuaJIT 2.0.4, Windows target
. "$(dirname "$0")/xw-env.sh"; S=$1 O=$2; mkdir -p "$O"; H="-O2 -w -DLUAJIT_TARGET=LUAJIT_ARCH_X64 -DLUAJIT_OS=LUAJIT_OS_WINDOWS"; set -e
clang-$V -O2 -w "$S/host/minilua.c" -lm -o $O/minilua
$O/minilua "$S/../dynasm/dynasm.lua" -LN -D WIN -D JIT -D FFI -D P64 -o $O/buildvm_arch.h "$S/vm_x86.dasc"
clang-$V $H -I$O -I"$S" -I"$S/../dynasm" "$S"/host/buildvm{,_peobj,_lib,_asm,_fold}.c -o $O/buildvm
libs=(); for l in base math bit string table io os package debug jit ffi; do libs+=("$S/lib_$l.c"); done
$O/buildvm -m peobj -o $O/lj_vm.o; for m in bcdef ffdef libdef recdef; do $O/buildvm -m $m -o $O/lj_$m.h "${libs[@]}"; done; $O/buildvm -m folddef -o $O/lj_folddef.h "$S/lj_opt_fold.c"
ls "$S"/{lj_,lib_}*.c "$S/xr_alloc.c" | grep -v ljamalg | xargs -d '\n' -P2 -I{} sh -c 'o='$O'/$(basename "$1" .c).o; clang-'$V' '"$XWC"' -w -O2 -DLUAJIT_OS=LUAJIT_OS_WINDOWS -I'$O' -I"$2" -c "$1" -o $o' _ {} "$S"
if [ -z "$NOPATCH" ]; then python3 -I "$XW/patches/luajit-unwind.py" "$S/lj_err.c" $O/lj_err.c; clang-$V $XWC -w -O2 -DLUAJIT_OS=LUAJIT_OS_WINDOWS -I$O -I"$S" -c $O/lj_err.c -o $O/lj_err.o; fi
rm -f $O/lua51.lib; llvm-ar-$V rcs $O/lua51.lib $O/*.o
