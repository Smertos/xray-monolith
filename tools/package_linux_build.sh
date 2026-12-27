#!/bin/bash
# Puts a finished native Linux R5 build into OUTPUT_DIR, ready to unpack over an
# Anomaly installation:
#   game/AnomalyR5-linux.tar.gz, game/README.txt, symbols/AnomalyR5.debug
# usage: package_linux_build.sh BUILD_DIR OUTPUT_DIR "description of the source commit"
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
build=$(cd "$1" && pwd)
output=$2
source_commit=$3
built=$root/_build/_game/bin_dbg
db0=db/mods/00_modded_exes_gamedata.db0

rm -rf "$output"
mkdir -p "$output"/{game,symbols,stage/bin/licenses,stage/db/mods}
stage=$output/stage

# gdb finds the symbols through the link if AnomalyR5.debug is beside AnomalyR5.
objcopy --only-keep-debug "$built/AnomalyR5" "$output/symbols/AnomalyR5.debug"
objcopy --strip-all --add-gnu-debuglink="$output/symbols/AnomalyR5.debug" "$built/AnomalyR5" "$stage/bin/AnomalyR5"

# Only the libraries beside the executable count, not those of the build machine.
cat > "$output/runpath.cmake" <<EOF
file(RPATH_SET FILE "$stage/bin/AnomalyR5" NEW_RPATH "\$ORIGIN")
EOF
cmake -P "$output/runpath.cmake"
rm "$output/runpath.cmake"

# A desktop often lacks these, or has another version. The C and C++ runtime
# must come from the system, because the graphics driver uses it too.
for library in libdxcompiler libSDL3 libopenal libcrypto; do
    path=$(ldd "$built/AnomalyR5" | awk -v name="$library.so" 'index($1, name) == 1 { print $3 }')
    install -m 755 "$path" "$stage/bin/$(ldd "$built/AnomalyR5" | awk -v name="$library.so" 'index($1, name) == 1 { print $1 }')"
done

# The licences of the engine and of these libraries. The system packages are those
# of Arch Linux.
licenses=$stage/bin/licenses
cp "$root/License.txt" "$licenses/X-Ray-Engine.txt"
cp "$root/src/3rd party/dxc/LICENSE-LLVM.txt" "$licenses/DXC-LLVM.txt"
cp "$root/src/3rd party/dxc/LICENSE-MIT.txt" "$licenses/DXC-MIT.txt"
cp "$root/src/3rd party/dxc/LICENSE-MS.txt" "$licenses/DXC-MS.txt"
cp /usr/share/licenses/sdl3/LICENSE "$licenses/SDL3.txt"
cp /usr/share/licenses/openssl/LICENSE.txt "$licenses/OpenSSL.txt"
cp /usr/share/licenses/spdx/LGPL-2.0-or-later.txt "$licenses/OpenAL-Soft.txt"
{
    echo "Unmodified libraries from Arch Linux packages. Their source code:"
    LC_ALL=C pacman -Qi sdl3 openal openssl | grep -E '^(Name|Version|URL|Licenses) ' | sed 's/^Name/\n&/'
    printf '\nlibdxcompiler.so: https://github.com/microsoft/DirectXShaderCompiler\n'
} > "$licenses/SOURCES.txt"

"$root/tools/pack_gamedata.py" "$root/gamedata" "$root/compressor/build_patch.ltx" "$stage/$db0"

newest() { objdump -T "$stage/bin/AnomalyR5" "$stage"/bin/lib* | grep -oE "\b$1_[0-9.]+" | sort -uV | tail -1; }

# The variables that tools/package_readme.txt needs.
export TITLE="AnomalyR5 for Linux" SOURCE_COMMIT=$source_commit EXECUTABLE=AnomalyR5
SHADER_ABI=$(awk '/#define XRAY_R5_GAMEPLAY_ABI_VERSION/ { print $3 }' "$root/gamedata/shaders/r5/common/abi_version.hlsl")
cached() { sed -n "s/^$1:[A-Z]*=//p" "$build/CMakeCache.txt"; }
compiler() { sed -n "s/^set(CMAKE_CXX_COMPILER_$1 \"\(.*\)\")/\1/p" "$build"/CMakeFiles/*/CMakeCXXCompiler.cmake; }
BUILD_INFO="$(cached CMAKE_BUILD_TYPE), $(compiler ID) $(compiler VERSION)"
if [ "$(cached XRAY_UNITY_BUILD)" = ON ]; then
    BUILD_INFO+=", unity build"
fi
# The last -O option counts.
OPTIMIZATION=$(cached CMAKE_CXX_FLAGS_RELEASE | grep -oE -- '-O[^ ]*' | tail -1)
BUILD_INFO+=", $OPTIMIZATION"
if [ "$OPTIMIZATION" = -O0 ]; then
    TITLE+="

NOT OPTIMIZED: this build is good for checking a change, but slow to play. For an
optimized build of a branch, open the Actions tab on GitHub, select \"Linux R5\" and
then \"Run workflow\", and choose the branch."
fi
INCLUDED=$(cd "$stage/bin" && echo lib*.so*)
REQUIREMENTS="- 64-bit Linux with $(newest GLIBC) and $(newest GLIBCXX) or newer. \"ldd --version\" shows
  the first number.
- A Vulkan 1.3 driver and the Vulkan loader (libvulkan.so.1).
- zlib, zstd and brotli, which most desktops have. If libbrotlienc.so.1 is missing,
  install libbrotli1 (Debian, Ubuntu) or libbrotlienc1 (openSUSE).
- PipeWire, PulseAudio or ALSA for sound."
export SHADER_ABI BUILD_INFO INCLUDED REQUIREMENTS
export BACKUP_COMMAND="cp -n $db0 00_modded_exes_gamedata.backup"
export RESTORE_COMMAND="cp 00_modded_exes_gamedata.backup $db0"
export UNPACK_COMMAND="tar -xzf /path/to/AnomalyR5-linux.tar.gz"
export START_COMMAND="bin/AnomalyR5"
export SYMBOLS_HINT="Put AnomalyR5.debug into the folder \"bin\" before you start gdb."
envsubst < "$root/tools/package_readme.txt" > "$output/game/README.txt"

# pigz writes the same format as gzip, but uses all cores.
compressor=$(command -v pigz || echo gzip)
tar --use-compress-program="$compressor" -cf "$output/game/AnomalyR5-linux.tar.gz" --owner=0 --group=0 -C "$stage" bin db
rm -r "$stage"
ls -l "$output"/*
