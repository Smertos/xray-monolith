# Native R5 Main Menu: Implementation Plan

Status: approved design translated into breadth-first implementation slices.

Date: 2026-07-29

Approved design: `f112072f4`,
[`2026-07-29-native-r5-main-menu-design.md`](../specs/2026-07-29-native-r5-main-menu-design.md).

## Objective and stop condition

Produce a real native Linux `AnomalyR5` executable from the existing Monolith
engine, game, SDL3 platform layer, and engine-facing Vulkan R5 renderer. Run it
only from `_build/runtime/anomaly-smoke/` and stop when the archived Anomaly
content reaches a visible, interactive main menu with audio and clean shutdown.

Level loading and gameplay are not acceptance requirements for this plan.

## Execution rules

- Work breadth-first; address only blockers proven by the current launch.
- Keep R4 and all DirectX/Win32 import libraries out of the Linux link graph.
- Borrow narrowly applicable POSIX patterns from `/extra/Sources/open-xray-16`;
  do not import its OpenGL renderer or target graph wholesale.
- Serialize configure/build operations through `tools/run-heavy --`; use no
  more than four build jobs.
- Preserve `/extra/Games/Anomaly/` as read-only and run only from the existing
  repository-local smoke copy.
- Commit each independently working slice after its stated evidence passes.

## Slice 1: expose the real native game graph

### Changes

- Replace the native early return in `src/CMakeLists.txt` with a native module
  path that reaches the engine and its menu-time dependencies.
- Make the engine-facing `xrRenderPC_R5` target available on Linux instead of
  exposing only `xrRenderPC_R5Core` and the tracer.
- Split Windows-only resources, D3D imports, Discord staging, libraries, and
  executable properties out of the portable `xrEngine` target definition.
- Keep the existing target name and set the native output name to `AnomalyR5`.
- Add only menu-reachable modules; classify each native link/configure error as
  portable, guarded, SDL-replaced, or Windows-only.

### Evidence

- Native preset configures the real `xrEngine` target.
- The target reaches the linker without any D3D, DirectInput, Win32 resource,
  or Windows import-library edge.

### Commit

`build(linux): expose native R5 game target`

## Slice 2: portable process and engine lifecycle

### Changes

- Factor the reusable startup body behind one platform-neutral application
  entry function.
- Retain `WinMain` as a Windows adapter and add a POSIX `main` adapter.
- Normalize native command-line input without introducing platform types into
  engine policy.
- Guard or narrowly adapt pre-menu Windows process, timing, diagnostics,
  module-lifecycle, and dynamic-library assumptions as the first launch proves
  them reachable.
- Use the existing SDL3 platform runtime for window and event ownership.

### Evidence

- Focused entry/argument tests pass.
- `AnomalyR5` starts, creates its log, initializes core services, and exits
  deterministically on an injected/pre-menu failure.

### Commit

`feat(linux): enter the native engine lifecycle`

## Slice 3: reach archived Anomaly menu initialization

### Changes

- Launch from the smoke root with its real `fsgame.ltx` and mount its existing
  archives through the current engine resource system.
- Port only the native gaps reached while initializing configuration, LuaJIT,
  sound, game-persistent state, UI, and main-menu scripts.
- Correct platform path, module suffix, and dynamic-library assumptions at
  their owning seams without changing logical resource names or archive
  precedence.
- Improve startup diagnostics whenever a failed phase lacks an actionable
  error.

### Evidence

- The log proves archive mounts and successful configuration/script lookup.
- Startup reaches the real menu creation path; if rendering is still blocked,
  the log identifies that boundary precisely.

### Commit

`feat(linux): initialize archived Anomaly menu data`

## Slice 4: render and interact with the main menu through R5

### Changes

- Connect the engine-facing R5 renderer to the SDL Vulkan surface in the real
  engine lifecycle.
- Preserve Vulkan 1.3, volk, vendored headers, DXC-to-SPIR-V, dynamic
  rendering/state, and mandatory validation behavior already established by
  R5.
- Route loading, UI, text, and menu draws through the current R5 frontend; do
  not add a demo loop, placeholder menu, OpenGL fallback, or invented shaders.
- Close native input, audio, resize, and shutdown gaps demonstrated by the
  running menu.

### Evidence

- Native log shows R5 selection, Vulkan 1.3 initialization, and no Vulkan
  validation errors.
- Screenshot shows the real Anomaly main menu.
- Keyboard and mouse interaction work, menu audio is audible, and normal exit
  returns status zero without leaks or fatal shutdown diagnostics.

### Commit

`feat(linux): launch the Anomaly main menu with R5`

## Final review

Review the complete range after the runtime discriminator passes. Because this
repository forbids unrequested subagents, perform the standards/spec review in
the primary session. Re-run focused tests, the native target build, and the
main-menu smoke after any review fix. Record any gameplay-only gaps as follow-up
work rather than expanding this plan.
