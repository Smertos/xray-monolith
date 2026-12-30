#!/bin/bash
# Puts a finished windows-r5-vulkan build into OUTPUT_DIR, ready to unpack over an
# Anomaly installation:
#   game/AnomalyR5-windows.zip, game/README.txt, symbols/AnomalyR5.map
# usage: package_windows_build.sh OUTPUT_DIR "description of the source commit"
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
output=$(realpath -m "$1")
source_commit=$2
built=$root/_build/_game/bin_dbg
db0=db/mods/00_modded_exes_gamedata.db0

rm -rf "$output"
mkdir -p "$output"/{game,symbols,stage/bin,stage/db/mods}
stage=$output/stage

cp "$built"/{AnomalyR5.exe,SDL3.dll,dxcompiler.dll} "$stage/bin/"
cp -r "$built/licenses" "$stage/bin/licenses"
cp "$built/AnomalyR5.map" "$output/symbols/"
"$root/tools/pack_gamedata.py" "$root/gamedata" "$root/compressor/build_patch.ltx" "$stage/$db0"

# The variables that tools/package_readme.txt needs.
export TITLE="AnomalyR5 for Windows" SOURCE_COMMIT=$source_commit EXECUTABLE=AnomalyR5.exe
SHADERS=$(cd "$root/gamedata/shaders/r5" && find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -c1-12)
BUILD_INFO="Release, made on Linux with Clang $(sed -n 's/^LLVM_VERSION = "\(.*\)"/\1/p' "$root/toolchain/windows/build.py"), unity build, -O3.
             Automatic tests ran only under Wine, not on Windows."
INCLUDED="SDL3.dll dxcompiler.dll"
REQUIREMENTS="- 64-bit Windows 10 version 1903 or newer, or Windows 11.
- A graphics driver with Vulkan 1.3.
- The commands below are for the Command Prompt (cmd.exe). The program is not
  signed, so Windows can show a warning at the first start."
export SHADERS BUILD_INFO INCLUDED REQUIREMENTS
export BACKUP_COMMAND="if not exist 00_modded_exes_gamedata.backup copy ${db0//\//\\} 00_modded_exes_gamedata.backup"
export RESTORE_COMMAND="copy 00_modded_exes_gamedata.backup ${db0//\//\\}"
export UNPACK_COMMAND='tar -xf C:\path\to\AnomalyR5-windows.zip'
export START_COMMAND='bin\AnomalyR5.exe'
export SYMBOLS_HINT="AnomalyR5.map has the address of every function."
envsubst < "$root/tools/package_readme.txt" | sed 's/$/\r/' > "$output/game/README.txt"

(cd "$stage" && cmake -E tar cf "$output/game/AnomalyR5-windows.zip" --format=zip bin db)
rm -r "$stage"
ls -l "$output"/*
