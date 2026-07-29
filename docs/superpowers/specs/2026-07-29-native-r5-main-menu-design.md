# Native R5 Main Menu Design

Status: approved architecture; awaiting written-spec review

Date: 2026-07-29

Branch baseline: `feat/overhaul` at `6bb31970`

## Objective and Boundary

Build the first real native Linux game executable for xray-monolith. It must
use the existing game and engine code, SDL3 platform services, and the Vulkan
R5 renderer to reach Anomaly's real interactive main menu from the disposable
smoke runtime.

This is the first native-launch tracer, not the complete Linux port and not a
renderer-parity milestone. It deliberately stops before loading into a level.
Full R4-to-R5 rendering parity remains governed by the existing cross-platform
R5 design.

Expected outcome:

- a native `xrEngine` CMake target whose Linux output is `AnomalyR5`;
- startup through a POSIX entry point and shared, platform-neutral engine
  lifecycle;
- archive-backed Anomaly resources, scripts, configuration, UI, and audio
  sufficient for the real main menu;
- R5 as the only renderer compiled into the native executable;
- repeatable launch from `_build/runtime/anomaly-smoke/`.

The final artifact is the source and CMake integration for that executable,
plus proportional build, test, log, screenshot, interaction, and shutdown
evidence. The stop condition is a visible and responsive main menu, working
menu audio, and clean exit on the native build. Level loading and gameplay are
separate follow-up slices.

## Chosen Approach

Evolve the existing engine target into a cross-platform target while preserving
the current Monolith module graph.

Two alternatives were rejected for this slice:

1. Extracting a new platform-neutral `xrEngineRuntime` library first would
   create a broad structural migration before an end-to-end native result.
2. Importing OpenXRay's native target graph wholesale would mix a materially
   different engine fork and its OpenGL assumptions into Monolith.

The OpenXRay checkout may be used as a source of proven Linux entry-point,
library-linking, and POSIX compatibility patterns. Code is adopted selectively
only when it fits Monolith's current contracts. Its OpenGL renderer is not
imported.

## Architecture

```text
POSIX main
    -> shared engine application entry
        -> xrCore and filesystem/archive initialization
        -> SDL3 platform runtime and input
        -> sound, scripting, game, and UI modules
        -> engine-facing xrRenderPC_R5
            -> SDL Vulkan surface
            -> Vulkan 1.3 R5 backend
        -> Anomaly main-menu loop
        -> ordered shutdown
```

Windows retains `WinMain` as a thin adapter into the same application entry.
Linux supplies a conventional `main`. Neither entry point owns engine policy.
Platform-specific argument normalization and process setup end at that seam.

The native executable statically links the existing engine, game, scripting,
physics, resource, networking, sound, and UI implementation wherever their
current target shape permits it. Native CMake must stop returning after only
the R5 core/tracer targets; it will expose the real engine-facing R5 target and
the minimum transitive module graph required by menu startup.

R5 remains Vulkan-only. Native targets must not link Direct3D, DirectInput,
Win32 resources, DXErr, or Windows DLL import/staging targets. R4 remains the
behavioral oracle and Windows renderer but is not part of the Linux binary.

SDL3 owns the native window, event pump, keyboard/mouse input, and Vulkan
surface creation. Existing engine abstractions continue to own engine state
and game behavior; raw SDL types do not spread into game or renderer policy.

## Components and Migration Seams

### Application entry

Factor the reusable body of the current Windows startup path behind one
platform-neutral function. The POSIX entry converts `argc`/`argv` to the
engine's expected command-line representation and invokes it. Windows-only DPI,
module-lifecycle, exception, and process APIs remain guarded in the Windows
adapter or receive a narrow portable implementation.

### Native build graph

Remove the native early-return behavior that prevents the game graph from being
configured. Classify each dependency reached by `xrEngine` as:

- already portable and linked unchanged;
- portable after a narrow source/build guard;
- replaced by the existing SDL/platform adapter;
- excluded because it belongs only to R4 or Windows packaging.

Only dependencies proven reachable before or within the main menu belong in
this slice. Gameplay-only platform gaps are recorded for the next tracer rather
than preemptively ported.

### Engine-facing R5

Build `xrRenderPC_R5`, not only `xrRenderPC_R5Core`, on Linux. Preserve the
existing engine renderer contract and the R5 Vulkan 1.3 floor, vendored Vulkan
headers, volk dispatch, VMA usage where already justified, DXC-to-SPIR-V shader
path, and dynamic-rendering implementation.

No placeholder renderer or OpenGL fallback is permitted. Menu and loading
draws travel through the same engine-facing R5 module that later gameplay will
use.

### Content and runtime

All runtime testing occurs in `_build/runtime/anomaly-smoke/`. The canonical
`/extra/Games/Anomaly/` tree remains read-only. The native executable consumes
the smoke root's existing `fsgame.ltx`, archives, configuration, scripts, and
media; this slice does not introduce loose-content overrides.

Platform-dependent path and module-extension assumptions are corrected at
their owning boundary. Archive precedence and logical resource names remain
engine semantics and must not be rewritten to host filesystem conventions.

## Startup Data Flow

1. The Linux launcher receives the smoke-root command line.
2. Shared startup initializes core services and resolves `fsgame.ltx`.
3. The resource system mounts the existing archive and loose-resource view.
4. SDL creates the window and supplies the Vulkan instance extensions/surface.
5. The engine selects R5 and initializes its engine-facing renderer.
6. Sound, Lua, game-persistent state, UI, and menu scripts initialize through
   their existing engine order.
7. The regular device loop renders and pumps input until the user exits.
8. Modules shut down in reverse ownership order and the process returns zero.

This preserves the real game's lifecycle. A custom native demo loop or a
hard-coded imitation of the menu does not satisfy the tracer.

## Failure Handling and Diagnostics

Every failure before the menu must produce a specific log record naming the
initialization phase and underlying error. Fatal startup failures return a
nonzero process status after releasing resources already acquired.

The native path must distinguish at least:

- command-line or smoke-root discovery failure;
- archive/resource resolution failure;
- missing native shared library or module;
- SDL window or event initialization failure;
- Vulkan loader, device, feature, surface, or swapchain failure;
- DXC/shader lookup or compilation failure;
- Lua/UI/menu initialization failure;
- sound initialization failure.

Khronos validation remains mandatory for the current R5 development build.
Validation output is diagnostic evidence, but application-side contract and
resource errors still require direct logs because Vulkan layers cannot detect
missing engine data or incorrect menu sequencing.

## Validation

Validation proceeds breadth-first:

1. Configure the existing native preset and build the real `xrEngine` target,
   serialized through `tools/run-heavy --` with at most four compiler jobs.
2. Run focused unit/contract tests for any entry-point, argument, path, or SDL
   seam changed by the port.
3. Launch `AnomalyR5` only from `_build/runtime/anomaly-smoke/` with the real
   smoke `fsgame.ltx`.
4. Preserve a native engine log showing archive mounts, R5 selection, Vulkan
   1.3 initialization, menu script/UI initialization, and no validation errors.
5. Preserve a screenshot of the real main menu.
6. Confirm keyboard and mouse interaction, menu audio, and clean user-driven
   exit with process status zero.

Before each new build or launch, close only an earlier test game known to have
been launched by this work. Never terminate a game the user may be using.

## Non-goals

This slice does not promise:

- level loading, saves, gameplay, or multiplayer;
- complete native parity for gameplay-only modules;
- complete R4 visual parity;
- packaging or installation outside the smoke runtime;
- a new renderer abstraction, resource system, launcher framework, or OpenGL
  backend;
- changes to canonical Anomaly files.

The next native tracer begins from the proven menu executable and targets
loading an actual save or level. It must be designed from the concrete failures
observed after this stop condition, not anticipated in this slice.
