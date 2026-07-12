# XRA-78: SDL3 DirectInput Removal Design

## Scope contract

This is an explicitly approved production migration with a bounded objective:
remove DirectInput from engine input and make SDL3 the sole keyboard, text, and
mouse backend. The final artifact is the engine change, deterministic tests,
and local build/runtime evidence recorded on XRA-78. Work stops when the
existing keyboard/text behavior remains intact, mouse behavior reaches the
legacy receiver callbacks through the neutral input path, and the acceptance
scan of first-party `src/` (excluding only `src/3rd party`) finds no DirectInput
header, version macro, type, API call, pragma link, target link, or input-side
`HWND` dependency, and no `SM_SWAPBUTTON` or `ClipCursorToClient` escape hatch.

The work remains one Linear issue. Sketch, block-in, refine, and finish are
progress comments on XRA-78, not new tasks. Evidence from each pass determines
the next refinement; no adjacent platform or input framework is implied.

## Selected design

SDL3 extends the input path already used by keyboard and text:

```text
SDL3 mouse events
  -> PlatformRuntime
  -> neutral InputEvent
  -> InputSystem
  -> InputDispatcher
  -> CInput state and existing IInputReceiver callbacks
```

`SdlPlatformRuntimeBackend` translates main-window mouse button, relative and
absolute motion, and wheel events into SDL-free `InputEvent` values. Mouse
events join the same ordered frame segments and focus gates as keyboard events;
`CInput::MouseUpdate` and its separate DirectInput polling clock disappear.
`InputSystem` owns held-button state and per-frame motion/wheel accumulation.
`InputDispatcher` snapshots the buttons held at frame start, publishes each
completed segment state before delivering
`IR_OnMousePress`, `IR_OnMouseRelease`, `IR_OnMouseMove`, and
`IR_OnMouseWheel`, then emits holds at frame end only for that snapshot. A
button receives no hold callback in its press frame, and its state is
revalidated immediately before each hold callback so synchronous releases or
focus changes suppress the callback.

Mouse-stop compatibility remains per-axis: motion starts or restarts that
axis's inactivity timer, new motion cancels the pending stop, and one
`IR_OnMouseStop` is emitted for X or Y after the legacy 25 ms inactivity
threshold. Focus loss and receiver transitions clear pending stop timers and
accumulated deltas. The timing source is injected into the neutral input logic
for deterministic fake-clock tests; it does not recreate a device polling
backend.

Keyboard scancodes, layout-independent bindings, UTF-8 text input, composition,
and their callback ordering are unchanged by this migration.

## Stable binding compatibility

DirectInput supplied constants, not the persistence contract. A small
project-owned input-code header holds the explicit numeric values used by
existing saves, configuration, scripts, console commands, UI labels, and C++
callers. Existing script/config-visible names such as `kW` and `mouse1` keep
their current values and Latin physical-key display names. Source-compatible
`DIK_*`, `DIMOFS_*`, and `MOUSE_*` spellings remain project-owned aliases where
changing their names would expand this migration. Every constants-only
first-party consumer migrates from `dinput.h` to this header; aliases do not
permit retaining a DirectInput header or library.

SDL scancodes and buttons translate explicitly into these stable values.
Layout-dependent keycodes are not accepted as binding identities. Tests
exhaustively enumerate every persisted keyboard and mouse numeric value and
every physical Latin key display name, rather than checking representative
entries.

SDL's installed headers define fixed left, middle, right, X1, and X2 button
identities. The engine therefore adopts a **physical-button policy**: callbacks
and bindings describe those buttons, independent of an operating-system
primary-button swap. `GetSystemMetrics(SM_SWAPBUTTON)` is removed. The complete
legacy mapping is:

| SDL button | Receiver callback index | Persisted binding | Numeric value |
| --- | ---: | --- | ---: |
| `SDL_BUTTON_LEFT` | 0 | `MOUSE_1` / `mouse1` | `0x151` |
| `SDL_BUTTON_RIGHT` | 1 | `MOUSE_2` / `mouse2` | `0x152` |
| `SDL_BUTTON_MIDDLE` | 2 | `MOUSE_3` / `mouse3` | `0x153` |
| `SDL_BUTTON_X1` | 3 | `MOUSE_4` / `mouse4` | `0x154` |
| `SDL_BUTTON_X2` | 4 | `MOUSE_5` / `mouse5` | `0x155` |
| SDL button 6 | 5 | `MOUSE_6` / `mouse6` | `0x156` |
| SDL button 7 | 6 | `MOUSE_7` / `mouse7` | `0x157` |
| SDL button 8 | 7 | `MOUSE_8` / `mouse8` | `0x158` |

Other SDL button numbers are ignored because the legacy receiver state has
eight slots. Wheel translation accumulates the vertical SDL `float` value,
multiplies it by `-1` when `direction == SDL_MOUSEWHEEL_FLIPPED`, and emits
legacy `+120` while the accumulator is at least `1.0` (subtracting `1.0`) or
`-120` while it is at most `-1.0` (adding `1.0`). This retains the signed
fractional remainder. Horizontal wheel input is explicitly ignored because the
legacy receiver contract has no horizontal-wheel callback.

## SDL mouse ownership

`PlatformRuntime` exposes only renderer-independent mouse operations and state:

- requested cursor policy: normal, window-confined, or relative;
- window confinement/grab for active interaction;
- cursor visibility;
- client-relative cursor position query; and
- client-relative cursor warp.

The SDL backend implements those operations with SDL3 window APIs, including
`SDL_SetWindowRelativeMouseMode`, `SDL_SetWindowMouseGrab`,
`SDL_GetMouseState`, and `SDL_WarpMouseInWindow`. Global `SDL_CaptureMouse` is
not used: confined mode is an SDL window grab, relative mode is SDL relative
mouse mode, and normal mode releases both. Engine input and UI code use this
contract instead of `GetCursorPos`, `ScreenToClient`, `ClipCursor`,
`GetSystemMetrics`, or an `HWND`.

The existing input-receiver stack is authoritative for requested cursor policy.
Default receivers request confined mode; gameplay `Level` and `DemoRecord`
receivers request relative mode. A visible UI cursor vetoes relative mode and
keeps the cursor confined. Hiding that cursor, releasing a receiver, or changing
focus recomputes the effective policy from current receiver state instead of
restoring a saved policy snapshot.

Cursor positions exposed to engine callers are client-relative physical pixels.
The SDL backend converts only at the SDL logical-coordinate/physical-pixel
boundary; relative motion remains raw and unscaled. If the drawable or logical
extent required for conversion is unavailable, the operation fails closed
rather than returning a guessed position or warp.

On focus loss, the ordered input stream releases every held key and mouse
button, clears accumulated motion/wheel state, stops text input, and disables
relative mode and window grab. No held input may survive a workspace switch. On
focus gain, SDL state is not sampled to synthesize presses; effective cursor
policy is recomputed only when the engine activation lifecycle permits input
delivery, and subsequent SDL events establish new held state.

The Win32 native-window bridge remains only at the typed R4/DX11 renderer
boundary. R5 and input initialization must not request or assert an `HWND`.

The current cursor/capture migration inventory is deliberately finite:

- `src/xrEngine/IInputReceiver.cpp`: screen/client cursor queries and its HWND
  overload;
- `src/xrGame/UICursor.cpp`: UI cursor query and warp;
- `src/xrGame/Level_input.cpp`: gameplay recenter warp;
- `src/xrGame/level_script.cpp`: all three script-facing mouse-state queries
  that currently branch on `GetSystemMetrics(SM_SWAPBUTTON)`;
- `src/xrGame/MainMenu.cpp`: pause/menu cursor clipping;
- `src/xrEngine/imgui_base.cpp`: ImGui requested-position warp;
- `src/xrEngine/XR_IOConsole.cpp`: console cursor save and restore; and
- `src/xrEngine/Device_cursor.h`: the obsolete HWND-based client clipping
  helper, deleted after its renderer callers migrate; and
- renderer reset side effects in `src/Layers/xrRender/HW.cpp` and
  `src/Layers/xrRenderDX10/dx10HW.cpp`: renderer reset must neither raise/focus
  the window nor overwrite input-owned cursor policy.

Each site delegates through `PlatformRuntime` and therefore SDL3; none may call
Win32 cursor/capture APIs directly. Renderer reset behavior is otherwise
unchanged. Unrelated Win32 monitor enumeration and output-monitor selection are
outside this issue.

## DirectInput deletion boundary

The implementation removes from all first-party `src/` source and first-party
target/link definitions, excluding only `src/3rd party`:

- `dinput.h`, `DIRECTINPUT_VERSION`, and DirectInput capability/device structs;
- `IDirectInput8` and mouse-device ownership;
- `DirectInput8Create`, device creation, data formats, cooperative levels,
  buffer properties, polling, reacquire, and unacquire paths;
- compatibility acquisition methods whose only behavior was DirectInput;
- all three script-facing `GetSystemMetrics(SM_SWAPBUTTON)` branches, the two
  remaining backend swap queries, and the obsolete
  `ClipCursorToClient(HWND, ...)` helper;
- `#pragma comment(lib, "dinput8.lib")`, the `dinput8` target link dependency,
  and input-specific HWND assertions; and
- DirectInput-backed console buffer settings that no longer control anything.

Legacy receiver interfaces and persisted numeric input identities remain. They
are compatibility consumers of the neutral SDL path, not alternate backends.
The neutral event/state snapshot also owns Num Lock state for keypad handling;
the old Win32 polling disappears. Dead Caps Lock and layout-switch state are
removed rather than retained as unused platform compatibility paths.
The acceptance scan is repository-wide across that stated first-party boundary,
so constants-only game, UI, renderer, and core consumers must include the
project-owned codes rather than escape through `dinput.h`.

## Progressive implementation and validation

1. **Sketch:** translate SDL mouse button/motion/wheel events end to end and
   drive existing receiver callbacks in a deterministic test slice.
2. **Block-in:** replace cursor, capture, relative-mode, query, and warp call
   sites; delete DirectInput creation/polling/acquire code and linkage.
3. **Refine:** use local game smoke evidence for focus changes, menus, gameplay
   look/movement, button holds, wheel, capture, and cursor positioning; fix only
   demonstrated parity failures.
4. **Finish:** lock the proven behavior with focused tests and invert the
   existing migration contract so it forbids DirectInput rather than requiring
   the retained mouse backend.

Deterministic tests cover SDL-to-neutral conversion, event ordering, held and
edge button state, frame-start hold snapshots and revalidation, accumulated
motion, flipped and fractional wheel values, fake-clock per-axis mouse stops,
focus-loss release/cleanup, focus-regain policy restoration, all eight mouse
codes, all persisted keyboard codes/display names, and cursor-operation
delegation. The inverted source migration contract scans the entire stated
first-party boundary and rejects DirectInput headers/version macros/types/API
calls, pragma and target linkage, `SM_SWAPBUTTON`, `ClipCursorToClient`, Win32
cursor APIs in the inventoried seams, and any input-side native-window
requirement. Local build and runtime smoke are the final evidence; tests do not
substitute for mouse interaction in the game.

## Non-goals

- Controller, joystick, haptics, or gamepad migration.
- R4 or R5 renderer behavior beyond removing input's HWND dependency.
- A broader platform-API census outside the input and cursor seams touched here.
- Renaming every legacy input constant or changing persisted/script-visible
  bindings.
- New dependencies, a reusable migration framework, or changes to game scripts
  and gamedata.
