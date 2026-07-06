# CMake/Ninja MinGW Build Design

Issue: XRA-11

Branch baseline: `all-in-one-vs2022-wpo` at `78d398f0`

## Purpose

Add first-party CMake/Ninja build tooling that can produce the prioritized Windows x64 DX11 binaries from a Linux host with MinGW:

- `AnomalyDX11.exe`
- `AnomalyDX11AVX.exe`
- `ProfiledDX11.exe` with ProfiledDX11 parity when the profiled target set is selected

The design keeps the existing Visual Studio/MSBuild files as the audit baseline until CMake parity is proven. CMake is allowed to become the implementation path, but it is not allowed to redefine the target graph silently.

## Evidence Inputs

This document uses the completed Linear discovery work as input:

- `XRA-1`: confirmed the DX11, DX11-AVX, and ProfiledDX11 Visual Studio build matrix, output names, key definitions, and project graph.
- `XRA-2`: confirmed there is no existing first-party root CMake/Ninja graph for this checkout and that any Linux path must be separated from the Windows DX11 deliverable.
- `XRA-3`: identified the major MinGW blockers: missing CMake graph, DirectX/import-library strategy, MSVC-only source constructs, LuaJIT generation, resources/manifests, and third-party binary assumptions.

The current local inspection agrees with those issues: the branch is `all-in-one-vs2022-wpo` at `78d398f0`, only `AGENTS.md` is untracked, and MinGW/Ninja tools are installed on the host.

## Source Of Truth

The authoritative build inputs are:

- `src/engine-vs2022.sln`
- `src/Common.props`
- `src/batch_build.bat`
- the `.vcxproj` files for `xrEngine`, `xrRender_R4`, engine libraries, runtime libraries, and required third-party projects

The initial repository state had no root `CMakeLists.txt`, no `CMakePresets.json`, no `src/CMakeLists.txt`, and no top-level/toolchain `.cmake` file. The first implementation phase therefore created a new CMake graph instead of adapting an existing one.

The Visual Studio matrix defines the prioritized solution configurations at `src/engine-vs2022.sln:269`. `DX11|x64` maps `xrEngine` to `ReleaseR4|x64` at `src/engine-vs2022.sln:293`, `DX11-AVX|x64` maps it to `ReleaseR4-AVX|x64` at `src/engine-vs2022.sln:296`, and `ProfiledDX11|x64` maps it to `ProfiledDX11|x64` at `src/engine-vs2022.sln:311`.

`xrEngine` output names start from the Visual Studio audit baseline: `ReleaseR4` and `ProfiledDX11` both emit `AnomalyDX11` at `src/xrEngine/xrEngine.vcxproj:225` and `src/xrEngine/xrEngine.vcxproj:231`; `ReleaseR4-AVX` emits `AnomalyDX11AVX` at `src/xrEngine/xrEngine.vcxproj:255`. CMake intentionally names the profiled package executable `ProfiledDX11.exe` so all selected executable targets can coexist in one distribution `bin/` directory. `Common.props` defines the VS game output root as `_build/_game/` through `xrGameDir` at `src/Common.props:13`.

## Target Scope

The first CMake target graph covers the reduced DX11 graph needed by the prioritized executables:

- `xrEngine`
- `xrRender_R4`
- `xrCore`
- `xrCDB`
- `xrCPU_Pipe`
- `xrXMLParser`
- `xrAPI`
- `xrGame`
- `xrNetServer`
- `xrParticles`
- `xrPhysics`
- `xrSound`
- source-built third-party libraries directly required by those targets
- imported binary/system libraries required by Windows DX11 linking

The first graph does not include DX8, DX9, DX10, verified builds, renderer modernization, or native Linux gameplay validation. Those paths remain visible as design constraints but are not deliverables for this project unless separate Linear issues reopen them.

## CMake Layout

Use hand-authored CMake files backed by audit checks against `.vcxproj` data.

Planned file layout:

- `CMakeLists.txt`: root project, languages, global options, output directories, and `src` entrypoint
- `CMakePresets.json`: named configure/build presets for MinGW, MSVC, and Linux design paths
- `cmake/toolchains/mingw-w64-x86_64.cmake`: Linux-hosted MinGW toolchain
- `cmake/XRayOptions.cmake`: normalized project options and selected build variant
- `cmake/XRayCompiler.cmake`: compiler family detection and flag translation
- `cmake/XRayTargets.cmake`: shared target defaults, include roots, definitions, PCH helpers
- `cmake/XRayResources.cmake`: Windows resource and `windres` handling
- `cmake/XRayImports.cmake`: Windows SDK, DirectX, D3DX, NVAPI, DXERR, OpenAL, and optional binary import targets
- `tools/build/vcxproj_audit.py`: source/define/include/link comparison against selected `.vcxproj` files
- `src/CMakeLists.txt`: adds engine, renderer, runtime, and third-party target subdirectories

Prefer target-local declarations. Avoid global source filtering that hides platform-specific files. A Windows-only file should appear beside its owning target with a condition or helper that says why it is included only for Windows/MinGW/MSVC.

## Presets And Variants

Required MinGW configure presets:

- `mingw-dx11`
- `mingw-dx11-avx`
- `mingw-profiled-dx11`

Required MinGW build presets:

- `mingw-dx11`
- `mingw-dx11-avx`
- `mingw-profiled-dx11`

Designed but not Linux-host validated by default:

- `msvc-dx11`
- `msvc-dx11-avx`
- `msvc-profiled-dx11`
- `linux-gcc`

The MinGW presets use Ninja and the `x86_64-w64-mingw32-*` tools. The current host has `cmake`, `ninja`, `x86_64-w64-mingw32-gcc`, `x86_64-w64-mingw32-g++`, `x86_64-w64-mingw32-windres`, `x86_64-w64-mingw32-objdump`, and `wine` installed.

Expected commands:

```sh
cmake --list-presets
cmake --preset mingw-dx11
cmake --build --preset mingw-dx11 --target xrEngine -j$(nproc)
cmake --preset mingw-dx11-avx
cmake --build --preset mingw-dx11-avx --target xrEngine -j$(nproc)
cmake --preset mingw-profiled-dx11
cmake --build --preset mingw-profiled-dx11 --target xrEngine -j$(nproc)
```

Artifact checks:

```sh
file _build/_game/bin_dbg/AnomalyDX11.exe
file _build/_game/bin_dbg/AnomalyDX11AVX.exe
file _build/_game/bin_dbg/ProfiledDX11.exe
x86_64-w64-mingw32-objdump -p _build/_game/bin_dbg/AnomalyDX11.exe
x86_64-w64-mingw32-objdump -p _build/_game/bin_dbg/AnomalyDX11AVX.exe
x86_64-w64-mingw32-objdump -p _build/_game/bin_dbg/ProfiledDX11.exe
```

Wine smoke comes after PE production:

```sh
wine _build/_game/bin_dbg/AnomalyDX11.exe -help
wine _build/_game/bin_dbg/AnomalyDX11AVX.exe -help
wine _build/_game/bin_dbg/ProfiledDX11.exe -help
```

If game data is required for a deeper smoke, copy `/extra/SteamLibrary/steamapps/common/Stalker Call of Pripyat/` to a test directory and run against the copy. Do not modify the Steam install in place.

## Variant Semantics

`mingw-dx11` mirrors Visual Studio `DX11|x64`:

- `xrEngine`: `ReleaseR4|x64`
- `xrRender_R4`: `Release|x64`
- executable output: `AnomalyDX11.exe`
- key `xrEngine` definitions: `STATIC_RENDERER_R4`, `NDEBUG`, `WIN32`, `_WINDOWS`, `ENGINE_BUILD`, `_SECURE_SCL=0`, `AL_LIBTYPE_STATIC`
- key renderer definitions: `USE_DX11`, `WIN32`, `NDEBUG`, `_WINDOWS`, `_USRDLL`, `XRRENDER_R4_EXPORTS`, `_SECURE_SCL=0`

`mingw-dx11-avx` mirrors Visual Studio `DX11-AVX|x64`:

- `xrEngine`: `ReleaseR4-AVX|x64`
- `xrRender_R4`: `Release-AVX|x64`
- executable output: `AnomalyDX11AVX.exe`
- same DX11 definitions as the non-AVX target
- AVX enabled through `-mavx` for MinGW and `/arch:AVX` for MSVC

`mingw-profiled-dx11` mirrors Visual Studio `ProfiledDX11|x64`:

- `xrEngine`: `ProfiledDX11|x64`
- `xrRender_R4`: `ProfiledDX11|x64`
- executable output: `ProfiledDX11.exe`
- adds `XRCORE_PROFILER` where the VS projects add it
- preserves project-specific profiler exceptions, including `xrPhysics` mapping to `ProfiledNew|x64` and `luabind` mapping to `Profiled|x64`
- disables whole-program/LTO behavior unless a target has evidence that it should remain enabled

## Target Naming

CMake target names should match project identity where possible:

- `xrEngine` for the executable target
- `xrRender_R4` for the DX11 renderer static library
- existing library names such as `xrCore`, `xrGame`, `xrSound`, `xrPhysics`
- third-party targets prefixed when needed to avoid collisions, for example `thirdparty_luajit` or `thirdparty_openal`

The final executable target name can stay `xrEngine` internally, but the output name must be set per variant:

- `AnomalyDX11` for `mingw-dx11`
- `AnomalyDX11AVX` for `mingw-dx11-avx`
- `ProfiledDX11` for `mingw-profiled-dx11`

Build aliases may be added for ergonomics only after the canonical executable target and output names are correct.

## Dependency Model

Treat Visual Studio `ProjectReference` entries as the baseline dependency graph. `xrEngine` directly references the core/runtime/third-party projects and conditionally references `xrRender_R4` for `ReleaseR4`, `ReleaseR4-AVX`, and `ProfiledDX11` at `src/xrEngine/xrEngine.vcxproj:1168`.

`xrRender_R4` is a static library in the VS graph. Its DirectX and NVAPI link entries must be represented as transitive interface requirements or final executable link requirements in CMake. Do not model R4 as an independently linked renderer DLL for this project.

The R4 link assumptions include `dxguid`, `d3dx11`, `D3DCompiler`, `d3d11`, `dxgi`, `nvapi`, `dxerr`, and `d3d10` from `src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj:146`. `xrEngine` also links Windows/media/audio libraries such as `vfw32`, `winmm`, `OpenAL32`, `giflib`, `libogg_static`, and `libtheora_static` from `src/xrEngine/xrEngine.vcxproj:400`.

MinGW must not consume incompatible MSVC `.lib` files by accident. `XRayImports.cmake` should either find a MinGW-compatible import library, generate or name a compatible `.a` import library, use a MinGW system library, or fail configure with a message that names the missing dependency and the owning Linear issue.

## Platform-Specific Sources

Represent platform specificity at the target boundary:

- common source lists live with the owning target
- Windows-only sources are added under `if(WIN32)` or a helper such as `xray_target_windows_sources`
- MinGW-only compatibility files are gated by compiler ID or `XRAY_COMPILER_MINGW`
- MSVC-only files remain visible behind `XRAY_COMPILER_MSVC`
- Linux-only design hooks are visible but not claimed buildable unless tested

When a file cannot compile under MinGW because of MSVC-only SEH, inline assembly, `__interface`, `__super`, `__uuidof`, old `stdext` usage, or CRT handler assumptions, prefer a narrow compatibility shim or local conditional. Broad rewrites are deferred until compile evidence proves they are needed.

## Third-Party Strategy

Use source-built CMake targets where the source is present and practical: `crypto`, `cximage`, `giflib`, `imgui`, `lua-extensions`, ODE, OpenAL, JPEG, Ogg, Theora, Vorbis, DXERR, and similar libraries.

Handle binary or SDK dependencies as explicit imported targets: DirectX/D3DX/D3DCompiler, NVAPI, OpenAutomate, ReShade compatibility pieces, BugTrap, StackWalker, and other libraries that are not immediately source-buildable.

LuaJIT is a first-class risk because the current VS project uses a Windows/MSVC batch and object generation flow. The CMake design must support a host-tool or MinGW-compatible LuaJIT generation path before claiming `xrGame` parity.

## Validation Ladder

Each implementation phase must leave concrete validation evidence:

1. Preset discovery: `cmake --list-presets`
2. Toolchain configure: `cmake --preset mingw-dx11`
3. Variant configure: all three MinGW presets configure or fail with a tracked blocker
4. Target existence: Ninja lists `xrCore`, `xrRender_R4`, `xrEngine`, and produces `AnomalyDX11`, `AnomalyDX11AVX`, and `ProfiledDX11` output artifacts as appropriate
5. Incremental compile: core/static targets compile far enough to expose source blockers
6. Link: final executables link or missing imports are tracked precisely
7. Artifact identity: `file` reports PE32+ x86-64 for produced executables
8. Import inspection: `x86_64-w64-mingw32-objdump -p` shows expected Windows/DX imports
9. Runtime smoke: Wine launch reaches a controlled log/error without mutating the Steam install
10. Optional game-data smoke: a copied game directory is used for any runtime test needing game assets

## Audit Workflow

Use a small parser/check script plus manual review. The parser should read selected `.vcxproj` files and report:

- source files
- excluded files
- include directories
- preprocessor definitions
- PCH settings
- project references
- resource files
- link libraries
- output names

Initial audit targets:

- `src/xrEngine/xrEngine.vcxproj`
- `src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj`
- `src/xrCore/xrCore.vcxproj`
- `src/xrGame/xrGame.vcxproj`

The script should generate readable reports, not generate production CMake. Human-authored CMake remains the implementation because the port needs intentional compiler and library decisions that cannot be safely inferred from MSBuild XML.

## Linear Workflow

Keep the work mapped to the existing project:

- `XRA-11`: design document
- `XRA-14` and `XRA-13`: root CMake, presets, and MinGW toolchain
- `XRA-15`: reusable CMake helpers
- `XRA-16` through `XRA-19`: engine and runtime target graph
- `XRA-21` through `XRA-23`: third-party and imported binary libraries
- `XRA-24` and `XRA-25`: compiler compatibility and source blockers
- `XRA-26` and `XRA-27`: resources and DirectX/import libraries
- `XRA-28` through `XRA-30`: final binary builds
- `XRA-31`: artifact and launch smoke validation

When a blocker appears, first decide whether it truly requires human input. If it can be researched or reduced locally, keep working and add evidence to the owning issue. If it truly needs a decision from the user, set the issue to Human Needed with the exact question, commands attempted, evidence, and viable options, then continue other unblocked work.

## Risk Register

High-risk areas:

- DirectX/D3DX/D3DCompiler/NVAPI/DXERR import libraries may be unavailable or incompatible with MinGW.
- MSVC-only language and runtime constructs may block GCC parsing.
- LuaJIT object generation currently assumes a Windows/MSVC batch flow.
- Resource and manifest compilation may need `windres`-specific include and define handling.
- Some checked-in libraries may be MSVC COFF libraries that MinGW cannot consume safely.
- ProfiledDX11 has project-specific exceptions, especially `xrPhysics` and `luabind`, that must not be flattened into a single global profiler flag.

Mitigations:

- imported targets fail at configure with dependency-specific messages
- compatibility shims are introduced only where compile evidence requires them
- source-built libraries are preferred over binary reuse where practical
- audit reports compare CMake decisions with `.vcxproj` content before target parity is claimed
- each final binary claim requires PE identity and import inspection

## Definition Of Done

This design issue is done when:

- this document is present in the repository
- it references the XRA-1, XRA-2, and XRA-3 evidence through their findings and current repository evidence
- it names exact presets and commands
- it defines the source-of-truth policy
- it defines target naming, layout, platform source handling, validation, and risk handling
- it has no placeholder requirements

The overall project is not done until Linux-hosted MinGW CMake/Ninja builds produce the prioritized PE binaries and the artifacts pass the validation ladder.
