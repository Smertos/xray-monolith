#!/bin/bash
# ci-build.sh ladder|engine : build with only clang/lld/LLVM sources and experiment/win. Output: ~/out
set -eo pipefail
kind=$1; repo=$PWD; mkdir -p ~/w ~/dl/sdl ~/out; cd ~/w
ln -sfn "$repo/experiment/win" proto; ln -sfn "$repo" xray; J=$(nproc)
fetch() { # DIR URL COMMIT [sparse paths]
  git init -q "$1"; git -C "$1" remote add origin "$2"; local d=$1 c=$3; shift 3
  [ $# = 0 ] || git -C "$d" sparse-checkout set "$@"; git -C "$d" fetch -q --depth 1 --filter=blob:none origin "$c"; git -C "$d" checkout -q FETCH_HEAD; }
fetch llvm https://github.com/llvm/llvm-project 58df0ef89dd64126512e4ee27b4ac3fd8ddf6247 libcxx libcxxabi libunwind compiler-rt/lib/builtins compiler-rt/include libc &
fetch sdlsrc https://github.com/libsdl-org/SDL 4efb4a0d95e8187a77f2574d197e6843e483c5bf include &
curl -sfL -o ~/dl/sdl.zip https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22-win32-x64.zip; wait
echo "274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417  $HOME/dl/sdl.zip" | sha256sum -c; unzip -qo ~/dl/sdl.zip -d ~/dl/sdl; cp -r sdlsrc/include ~/dl/sdl/
. proto/scripts/xw-env.sh; export XW=$HOME/w/proto
python3 -I proto/scripts/gen-runtimes.py proto/sysroot llvm rt; ninja -C rt -j$J | tail -1 | cut -c1-120
T="$repo/src/3rd party"; proto/scripts/build-luajit.sh "$T/luajit-2/src" ~/w/lj
mkdir -p imp t; cp ~/dl/sdl/SDL3.dll "$T/dxc/bin/windows-x64/dxcompiler.dll" ~/out/
for d in SDL3 dxcompiler; do proto/scripts/dll2def.sh ~/out/$d.dll imp/$d.def; llvm-dlltool-20 -m i386:x86-64 -d imp/$d.def -l imp/$d.lib; done
(cd proto; llvm-rc-20 /fo $HOME/w/t/xw.res xw.rc)
windowed_device_tests() {
  mkdir -p dev
python3 -I proto/tests/window-device-tests.py $repo/tests/r5_vulkan_core/R5VulkanDeviceTests.cpp dev/dev.cpp > ~/out/devtests.txt
  n=xray_r5_vulkan_device_tests; c=$(ninja -C eng -t commands $n | grep -a -- "-c .*R5VulkanDeviceTests.cpp"); (cd eng; bash -c "$(echo "$c" | sed "s|-o [^ ]*\.o|-isystem $HOME/dl/sdl/include -o $HOME/w/dev/dev.o|; s|-c [^ ]*|-c $HOME/w/dev/dev.cpp|")" 2>&1 | grep -a error: || true)
  l=$(ninja -C eng -t commands $n | grep -a xw-link | tail -1 | grep -aoE "[^ ]*xw-link -o [^&]*"); o=$(echo "$l" | grep -oE "[^ ]*DeviceTests.cpp\.o"); (cd eng; bash -c "$(echo "$l" | sed "s|-o [^ ]*|-o $HOME/out/dev.exe $HOME/w/imp/SDL3.lib|; s|$o|$HOME/w/dev/dev.o|")")
}
cxx() { xwcxx -std=c++20 -O1 -w -MD "$@"; }
cxx -c proto/tests/9_exports.cpp -o t/9.o; xwlink ~/out/9.exe t/9.o
if [ $kind = ladder ]; then
  xwcc -O1 -c proto/tests/1_hello.c -o t/1.o; xwlink ~/out/1.exe t/1.o
  cxx -c proto/tests/2_cxx.cpp -o t/2.o; xwlink ~/out/2.exe t/2.o
  cxx -isystem ~/dl/sdl/include -isystem "$T/vulkan-headers/include" -c proto/tests/3_sdl_vulkan.cpp -o t/3.o; xwlink ~/out/3.exe t/3.o imp/SDL3.lib
  cxx -isystem "$T/dxc/include" -c proto/tests/4_dxc.cpp -o t/4.o; xwlink ~/out/4.exe t/4.o imp/dxcompiler.lib
  cxx -isystem "$T/luajit-2/src" -c proto/tests/5_lua.cpp -o t/5.o; xwlink ~/out/5.exe t/5.o lj/lua51.lib
  cxx -c proto/tests/8_paths.cpp -o t/8.o; xwlink ~/out/8.exe t/8.o; xwlink ~/out/8m.exe t/8.o t/xw.res
  cxx -c proto/tests/10_crash.cpp -o t/10.o; xwlink ~/out/10.exe t/10.o
  for d in ucrtbase kernel32 ws2_32; do sed 1,2d proto/sysroot/def/$d.def | sort -u | sed "s/^/$d.dll /"; done > ~/out/def-names.txt
else
  TC="-G Ninja -DCMAKE_TOOLCHAIN_FILE=$HOME/w/proto/cmake/xw-toolchain.cmake -DCMAKE_BUILD_TYPE=Release -DSDL3_DIR=$HOME/w/proto/cmake/SDL3"
  if [ $kind = engine ]; then
  fetch oals https://github.com/kcat/openal-soft dc7d7054a5b4f3bec1dc23a42fd616a0847af948
  cmake -S oals -B oalb $TC -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" -DLIBTYPE=STATIC -DALSOFT_BACKEND_SDL3=ON -DALSOFT_REQUIRE_SDL3=ON -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_INSTALL=OFF -DALSOFT_TESTS=OFF -DALSOFT_NO_CONFIG_UTIL=ON -DALSOFT_RTKIT=OFF $(for b in PIPEWIRE PULSEAUDIO ALSA OSS JACK PORTAUDIO SNDIO SOLARIS SDL2 OPENSL WAVE; do echo -DALSOFT_BACKEND_$b=OFF; done) > ~/oal.log || { tail -30 ~/oal.log; exit 1; }
  ninja -C oalb -j$J > ~/oal.log 2>&1 || { grep -a error: ~/oal.log | head; exit 1; }
  cxx -DAL_LIBTYPE_STATIC -isystem oals/include -isystem ~/dl/sdl/include -c proto/tests/7_openal.cpp -o t/7.o; xwlink ~/out/7.exe t/7.o oalb/libopenal.a imp/SDL3.lib
  else mkdir -p oalb oals/include; llvm-ar-20 rcs oalb/libopenal.a; fi
  cmake -S xray -B eng $TC -DXW_WINDOWS=ON -DXW_LUAJIT=$HOME/w/lj -DXW_IMP=$HOME/w/imp -DXRAY_BUILD_VARIANT=r5-vulkan -DXRAY_BUILD_WINDOWS_DX11=OFF -DXRAY_BUILD_NATIVE_LINUX=ON -DOPENAL_LIBRARY=$HOME/w/oalb/libopenal.a -DOPENAL_INCLUDE_DIR="$HOME/w/oals/include" -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" -DCMAKE_C_FLAGS_RELEASE="-O1 -DNDEBUG" > ~/conf.log 2>&1 || { tail -30 ~/conf.log; exit 1; }
  tests=$(ninja -C eng -t targets all | grep -oE "^xray_[a-z0-9_]+(tests|tracer): phony" | sed 's/: phony//' | sort -u)
  goals="xrEngine $tests"; [ $kind = engine ] || goals=xray_r5_vulkan_device_tests
  ninja -C eng -j$J -k0 $goals > ~/eng.log 2>&1 || { grep -aE "error: |undefined symbol" ~/eng.log | grep -v Loaded | sort | uniq -c | sort -nr | cut -c1-220 | head -60; exit 1; }
  windowed_device_tests || echo '##[warning]windowed device tests were not built'
  if [ $kind = engine ]; then
  A=$(dirname "$(find xray/_build -name libxrCore.a)"); D="-std=c++20 -w -fno-operator-names -D_MT -DXRAY_STATIC_BUILD -DNO_XRNEW -DNDEBUG"; X=$repo/src
  proto/scripts/xw-cxx $D -O1 -I$X/xrCore -I"$X/3rd party" -I$X -I$X/Include -I$repo/sdk/include -c proto/tests/6_xrcore.cpp -o t/6.o
  proto/scripts/xw-link -o $HOME/out/6.exe t/6.o $A/libxrCore.a; proto/scripts/xw-link -o $HOME/out/6m.exe t/6.o t/xw.res $A/libxrCore.a
  echo $tests | tr ' ' '\n' > ~/out/tests.txt; for t in $tests; do cp "$(find eng xray/_build -type f -name $t | head -1)" ~/out/$t.exe; done
  cp "$(find xray/_build -type f -name AnomalyR5)" ~/out/AnomalyR5.exe
  l=$(ninja -C eng -t commands xrEngine | grep -a "xw-link -o .*AnomalyR5" | tail -1 | grep -aoE "[^ ]*xw-link -o [^&]*"); (cd eng; bash -c "$(echo "$l" | sed "s|-o [^ ]*AnomalyR5|-o $HOME/out/AnomalyR5m.exe $HOME/w/t/xw.res|")")
fi
fi
for f in ~/out/*.exe; do llvm-readobj-20 --coff-imports $f | awk '/Name:/{d=$2} /Symbol:/{print d, $2}'; done | sort -u > ~/out/imports-$kind.txt
echo "== imports"; cut -d' ' -f1 ~/out/imports-$kind.txt | sort | uniq -c
echo "== origin of every header and linked file"; python3 -I proto/scripts/audit.py rt eng oalb t ~/out | tee ~/out/audit-$kind.txt; grep -q "UNEXPECTED files: 0" ~/out/audit-$kind.txt
rm -f ~/out/*.pdb ~/out/*.map ~/out/*.log; ls -la ~/out | awk '{print $5,$9}'
