# Testing

This file documents the local smoke-test workflows used for this branch. Keep
source game installations read-only and do runtime experiments only in disposable
copies under `_build/runtime`.

## Supported Windows Platforms

Windows builds support Windows 10 x64, version 1903 or newer, and Windows 11 x64,
and nothing else.
Windows on Arm and 32-bit Windows are not supported, and Windows Server is not a
target.

GitHub offers no Windows 10 or 11 x64 runner, so automatic tests may use its
Windows Server 2022 and 2025 runners as stand-ins. A pass there does not verify
a Windows build. A build counts as verified only after it has run on real
Windows 10 x64 and Windows 11 x64.

## Anomaly Smoke Test

Use this workflow when validating locally built Anomaly executables against a
real Anomaly game directory.

### Inputs

- Repo: the root of the checkout or worktree under test
- Read-only Anomaly source: `~/.local/share/xray-shared/Anomaly`
- Disposable Anomaly smoke root: `_build/runtime/anomaly-smoke`
- Dedicated Wine prefix: `_build/wine/xray-smoke-dxvk2071`

Do not use the host user Wine prefix or a Bottles prefix for this workflow.

### Prepare a Fresh Smoke Root

Copy Anomaly into a disposable directory. This is the only game directory that
should receive locally built executables or rebuilt Modded Exes archives.

```sh
cd "$(git rev-parse --show-toplevel)"

export XRAY_REPO="$PWD"
export ANOMALY_SRC=~/.local/share/xray-shared/Anomaly
export ANOMALY_SMOKE="$XRAY_REPO/_build/runtime/anomaly-smoke"

mkdir -p "$XRAY_REPO/_build/runtime"
rsync -a --delete "$ANOMALY_SRC/" "$ANOMALY_SMOKE/"
```

Before running `rsync --delete`, verify that `ANOMALY_SMOKE` points at
`_build/runtime/anomaly-smoke`, not at `~/.local/share/xray-shared/Anomaly`.

### Prepare the Wine Prefix

Create a repo-local Wine prefix and install the baseline runtime verbs. Run
`nocrashdialog` at least once so crashes go to logs/dumps instead of a blocking
Wine dialog.

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
mkdir -p "$WINEPREFIX"

wineboot -u
winetricks -q dxvk2071 vcrun2022 d3dcompiler_47 nocrashdialog
```

The R4 executables import `D3DCOMPILER_47.dll`. If that DLL is missing, install
`d3dcompiler_47` into the same prefix or stage a native copy beside the
executable. Do not substitute Wine's `d3dcompiler_46.dll` stub: it is not the
runtime used by the original R4 pipeline.

### Build Prerequisites

The CMake builds compile all C++ code as strict ISO C++26, with `-std=c++26` for
every target. `xray_configure_cxx_standard()` in `cmake/XRayCompiler.cmake` sets
the standard. The Visual Studio projects of the R4 executables set their own.

GCC 16.2 and older have a bug (PR c++/127218): a text search in constant data
can give a wrong result at compile time. CMake tests the compiler, prints a
warning, and keeps `std::string_view::find()` and similar functions safe. Do not
call `strchr`, `strrchr`, `strstr` or `memchr` on constant text in a `constexpr`
function. When CMake no longer prints the warning, remove this paragraph and
`xray_check_gcc_pr127218()`.

The native Linux build (`linux-r5-vulkan`) needs CMake 3.25 or newer, Ninja and
the items below. All other libraries, including libogg, Vulkan headers and DXC,
are in the repository.

- GCC 16 or Clang 23. Older versions are not tested. CI uses the Clang of the Arch snapshot in
  `.github/workflows/linux-r5.yml`, and GCC 16 once a night.
- The development packages of SDL3, OpenAL and OpenSSL.
- libpng 1.6 for the test `xray.image_codec`. Without it that test is not built.
- To run the renderer: a Vulkan loader and a driver. The test
  `xray.r5_vulkan_device` also needs `VK_LAYER_KHRONOS_validation` and is
  skipped without it. Mesa lavapipe is sufficient for the
  test, which is skipped without a driver. The test `xray.r5_level_loading`
  needs a driver too. It can also load the levels of a game and fails if R5
  drops one: start `xray_engine_tests R5LevelLoadingTests fsgame.ltx <level>...`
  in a folder with the `fsgame.ltx` and the `db` folder of the game, and with
  the `gamedata/shaders/r5` folder of this repository.

On Arch Linux:

```sh
sudo pacman -S --needed base-devel clang cmake ninja sdl3 openal openssl libpng \
    vulkan-icd-loader vulkan-swrast vulkan-validation-layers
```

Add `-DXRAY_UNITY_BUILD=ON` to compile many sources as one translation unit. A
cold build then takes less than half of the time, but each change recompiles a
whole group of files. CI builds this way with the preset
`linux-r5-vulkan-clang` and without optimization. Once a night it uses GCC with
`-O3` and compiles each source on its own. When a new file-scope name clashes
with another file, rename it, or add the file to `SKIP` in the
`xray_target_unity` call of its target.

The R4 executables can only be built on Windows with Visual Studio 2022. See
"How to compile exes" in the [README](README.md).

The Windows R5 build (`windows-r5-vulkan`) also runs on Linux. It needs Clang 23,
LLD 23, the LLVM tools, CMake, Ninja and Python 3.11 or later, or only Podman or
Docker and Python. It needs no MinGW and no Microsoft SDK. On Arch Linux:

```sh
sudo pacman -S --needed clang lld llvm cmake ninja python
```

With CMake 3.29 or later, `-DCMAKE_LINKER_TYPE=MOLD` links with
[mold](https://github.com/rui314/mold), which takes 0.3 seconds instead of 3 for
the game and for each test that contains the engine. CI does that, except for
the optimized builds.

If ccache is installed, GCC and Clang builds use it. To turn that off, configure
with `-DXRAY_ENABLE_CCACHE=OFF`.

### Build an Executable

CI attaches a Linux build to each run. Those of pushes and pull requests are not
optimized and too slow to play; for an optimized build of a branch, open the
Actions tab, select "Linux R5", then "Run workflow", and choose the branch.

Build the native Linux R5 executable `AnomalyR5` with CMake:

```sh
cd "$(git rev-parse --show-toplevel)"

cmake --preset linux-r5-vulkan-clang
cmake --build --preset linux-r5-vulkan-clang --target xrEngine -j4
```

Use the preset `linux-r5-vulkan-clang` for local builds: a cold build takes
about a fifth of the time that GCC needs with `linux-r5-vulkan`. Clang reads the
common headers of xrGame, with their templates, from one precompiled header,
while GCC repeats that work in each source file.

Build the Windows R5 executable `AnomalyR5.exe` on Linux with one command:

```sh
tools/run-heavy -- toolchain/windows/build.py
```

The command puts `AnomalyR5.exe`, `SDL3.dll`, `dxcompiler.dll` and the folder
`licenses` into `_build/_game/bin_dbg`. With `--container`, it runs in a pinned container. See
[the toolchain's README](toolchain/windows/README.md) for downloads, offline
builds and checks.

The GitHub workflow "Windows R5" does the same and attaches a playable build. It
never starts by itself: use "Run workflow" on the Actions page.

Build the R4 executables on Windows from `src/engine-vs2022.sln`. For crash
diagnosis, prefer the `ProfiledDX11` configuration because it keeps the smoke
binary distinct from the normal release names.

All local configure calls for this project should include
`-DCMAKE_EXPORT_COMPILE_COMMANDS=1` when it is not already supplied by the
preset.

### Stage Built Files

Copy only the built executable, its matching debug symbols if present, and
runtime DLLs from the build output into the smoke root.

```sh
cd "$(git rev-parse --show-toplevel)"

export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"
export EXE="ProfiledDX11.exe"

cp -v "_build/_game/bin_dbg/$EXE" "$ANOMALY_SMOKE/bin/"
cp -v _build/_game/bin_dbg/*.dll "$ANOMALY_SMOKE/bin/"
find _build/_game/bin_dbg -maxdepth 1 -name '*.pdb' \
    -exec cp -v {} "$ANOMALY_SMOKE/bin/" \;
```

Do not replace loose `gamedata`, unpack archives into `gamedata`, or edit game
scripts as part of staging.

### Rebuild Modded Exes Gamedata

The repo `gamedata/` is distributed as
`db/mods/00_modded_exes_gamedata.db0`. If a change under repo `gamedata/` must
be tested, rebuild that archive and replace only that archive in the smoke root.

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
export PACK_ROOT="$PWD/_build/pack-gamedata/compressor"
export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"

rm -rf "$PACK_ROOT"
mkdir -p "$PACK_ROOT/gamedata"
cp -a compressor/. "$PACK_ROOT/"
cp -a gamedata/. "$PACK_ROOT/gamedata/"

(
    cd "$PACK_ROOT"
    wine cmd /c 'call "! compress_gamedata.cmd"'
    mv -f gamedata.db0 00_modded_exes_gamedata.db0
)

cp -v \
    "$PACK_ROOT/00_modded_exes_gamedata.db0" \
    "$ANOMALY_SMOKE/db/mods/00_modded_exes_gamedata.db0"
```

This archive is the only Anomaly archive that may be replaced during this
workflow. Keep Anomaly's original loose `gamedata` as-is.

### Clear Generated Runtime State

Clear shader cache before comparing renderer behavior or after changing shader
code. Keep saves/logs when they are needed for reproducing a crash.

```sh
cd "$(git rev-parse --show-toplevel)"

export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"

rm -rf "$ANOMALY_SMOKE/appdata/shaders_cache"
mkdir -p \
    "$ANOMALY_SMOKE/appdata/logs" \
    "$ANOMALY_SMOKE/appdata/savedgames" \
    "$ANOMALY_SMOKE/appdata/screenshots"
```

### Launch

Agents must not launch the game on the owner's machine unless the owner asks for
that specific run. This also applies to the debugger runs below.

Run from the smoke root so `fsgame.ltx` resolves paths against the copied game
directory. Keep sound enabled; sound is part of the smoke test.

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"
export EXE="ProfiledDX11.exe"

cd "$ANOMALY_SMOKE"
WINEDEBUG=-all \
DXVK_LOG_LEVEL=info \
DXVK_LOG_PATH="$ANOMALY_SMOKE/appdata/logs" \
wine "bin/$EXE"
```

For debugger-first crash runs, use `winedbg --auto` with the same prefix and
working directory:

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"
export EXE="ProfiledDX11.exe"

cd "$ANOMALY_SMOKE"
WINEDEBUG=-all \
DXVK_LOG_LEVEL=info \
DXVK_LOG_PATH="$ANOMALY_SMOKE/appdata/logs" \
winedbg --auto "bin/$EXE"
```

When testing windowed-mode behavior, set windowed mode through the game options
or the smoke root's generated `appdata/user.ltx`. Do not change repo or source
Anomaly game-data files just to force a window mode.

### Manual Smoke Checklist

At minimum, validate:

- Main menu opens.
- New game starts and reaches playable state.
- Sound works.
- NPCs spawn in the starting area.
- Inventory, trade, dialogue, and task UI open.
- Travel between areas works.
- Weather, particles, trees, and common shaders render without obvious
  corruption.
- The game can run long enough for a short play session without a crash.

If the title card or "press any key" prompt is visible, wait for the prompt and
press a key once manually. Avoid sending early automated input while startup is
still transitioning.

### SDL3 Input Migration Smoke

Run this checklist in both renderer lanes using the same disposable smoke root:

- R4/DX11: set `EXE=ProfiledDX11.exe` (or the matching built DX11 executable)
  and use the normal launch command above.
- R5/Vulkan: set `EXE=AnomalyR5.exe` and use the same Wine prefix, working
  directory, and launch shape. R5 validation remains gated on a healthy NVIDIA
  RTX device on this host; do not count a software or other-GPU fallback as an
  NVIDIA runtime pass.

For each available lane, validate:

- With both RU and US layouts, the same physical movement/action keys work and
  key-binding labels remain Latin physical-key names after switching layouts in
  game.
- Console and main-menu text boxes accept both ASCII and Cyrillic text.
- Mouse look, vertical wheel input, and mouse buttons 1 through 8 work where
  the hardware exposes them.
- Gameplay relative mode has no edge stop or camera jump; menus and visible UI
  cursors remain confined to the game window.
- Inventory, PDA, console, pause menu, and main-menu nesting preserve the right
  cursor mode while opening and closing in different orders.
- Alt-Tab or a workspace switch releases held keyboard and mouse state, then
  recomputes the appropriate cursor mode on return without stuck movement,
  unwanted presses, camera jumps, or forced window focus.
- With display scaling enabled when available, the SDL cursor and rendered UI
  cursor stay aligned across the client area, including after resize/reset.

### Debugging Under Wine

Keep the first debug run close to the normal smoke run. Start with engine logs,
DXVK logs, and minidumps before enabling noisy Wine tracing.

For a crash repro, use `winedbg --auto` from the smoke root:

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"
export EXE="ProfiledDX11.exe"

cd "$ANOMALY_SMOKE"
WINEDEBUG=-all \
DXVK_LOG_LEVEL=info \
DXVK_LOG_PATH="$ANOMALY_SMOKE/appdata/logs" \
winedbg --auto "bin/$EXE"
```

If the normal crash evidence is not enough, enable narrow Wine channels and
redirect output to a file. Avoid `WINEDEBUG=+all`; it is too noisy and can pin
the CPU during game startup.

```sh
cd "$(git rev-parse --show-toplevel)"

export WINEPREFIX="$PWD/_build/wine/xray-smoke-dxvk2071"
export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"
export EXE="ProfiledDX11.exe"

cd "$ANOMALY_SMOKE"
WINEDEBUG=+seh,+tid,+loaddll \
DXVK_LOG_LEVEL=info \
DXVK_LOG_PATH="$ANOMALY_SMOKE/appdata/logs" \
winedbg --auto "bin/$EXE" > "$ANOMALY_SMOKE/appdata/logs/winedbg.log" 2>&1
```

For suspected D3D11/DXVK issues, increase only DXVK logging first:

```sh
cd "$ANOMALY_SMOKE"
WINEDEBUG=-all \
DXVK_LOG_LEVEL=debug \
DXVK_LOG_PATH="$ANOMALY_SMOKE/appdata/logs" \
winedbg --auto "bin/$EXE"
```

Keep these debug runs short and reproduce the smallest path to the crash. The
debug signal to capture is:

- The latest `xray_*.log`.
- Any `.mdmp` files under the smoke root.
- `winedbg.log` if narrow Wine channels were enabled.
- DXVK logs written to `appdata/logs`.

When a dump has a fault address, first map it to a loaded module before blaming
the last engine log line. Use `winedump dump -j module` to find the module base
and size. If the address falls in `ProfiledDX11.exe`, `AnomalyDX11.exe`, or
`AnomalyDX11AVX.exe`, resolve it against the exact matching binary from the
smoke run:

```sh
llvm-addr2line -f -C -e "$ANOMALY_SMOKE/bin/$EXE" <address-or-rva>
llvm-objdump -d --x86-asm-syntax=intel "$ANOMALY_SMOKE/bin/$EXE" | less
```

If Wine debugger output and minidumps do not provide enough context, add
temporary instrumentation to engine source, rebuild, retest, and then remove
that instrumentation after the issue is fixed. Do not disable sound, LuaJIT, or
game scripts just to make a crash disappear unless the task is explicitly to
test that variable.

### R5 Window Modes

CTest runs `xray.window_modes` with the SDL dummy driver. After a change to the
window code, also run it by hand on X11 and Wayland, with one and with two
displays, and on Wayland with a fractional scale. A virtual X server and a
headless compositor are enough. The test switches the display mode, so do not run
it on a desktop in use.

```sh
SDL_VIDEO_DRIVER=wayland tests/window_modes/xray_window_mode_tests
```

### R5 Vulkan Validation

R5 runs without the Vulkan validation layer by default. Add `-r5-validation` to
the command line to enable it. The layer must be installed; if it is missing, the
log contains `Validation was requested but ... is not installed` and the game
continues without it. With validation on, a validation error stops the renderer.

### Crash and Log Triage

After a crash, collect the log and dumps from the smoke root before changing
anything else.

```sh
cd "$(git rev-parse --show-toplevel)"

export ANOMALY_SMOKE="$PWD/_build/runtime/anomaly-smoke"

ls -lt "$ANOMALY_SMOKE/appdata/logs" | head -20
tail -250 "$ANOMALY_SMOKE/appdata/logs"/xray_*.log
find "$ANOMALY_SMOKE/appdata/logs" -maxdepth 1 -name '*.mdmp' -print
find "$ANOMALY_SMOKE" -maxdepth 3 -name '*.mdmp' -print
```

Use `winedump` as the first structured minidump pass:

```sh
winedump dump -j exception "$ANOMALY_SMOKE/appdata/logs/<dump>.mdmp"
winedump dump -j module "$ANOMALY_SMOKE/appdata/logs/<dump>.mdmp"
winedump dump -j thread "$ANOMALY_SMOKE/appdata/logs/<dump>.mdmp"
```

If logs and dumps do not identify the problem, add temporary instrumentation to
engine source, rebuild the executable, and retest. Remove temporary
instrumentation after the issue is fixed unless the instrumentation itself is an
intentional logging improvement.

### Guardrails

- Do not modify `~/.local/share/xray-shared/Anomaly`.
- Do not use the host user Wine prefix.
- Do not disable sound to make a smoke pass.
- Do not edit loose `gamedata` or scripts unless explicitly asked.
- Do not unpack `.db*` archives into loose `gamedata` to work around archive
  reads; diagnose archive loading or add temporary engine instrumentation.
- Do not replace archives except
  `db/mods/00_modded_exes_gamedata.db0` when rebuilding it from repo
  `gamedata/`.
- Keep cache/log/saves changes inside the disposable smoke root's `appdata`.
