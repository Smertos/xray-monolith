# XRA-78: SDL3 DirectInput Removal Design

## Scope contract

This is an explicitly approved production migration with a bounded objective:
remove DirectInput from engine input and make SDL3 the sole keyboard, text, and
mouse backend. The final artifact is the engine change, deterministic tests,
and local build/runtime evidence recorded on XRA-78. Work stops when the
existing keyboard/text behavior remains intact, mouse behavior reaches the
legacy receiver callbacks through the neutral input path, and first-party input
code neither includes, links, creates, polls, acquires, nor otherwise depends on
DirectInput or an input-side `HWND`.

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
`InputDispatcher` publishes the completed segment state before delivering
`IR_OnMousePress`, `IR_OnMouseRelease`, `IR_OnMouseMove`, and
`IR_OnMouseWheel`, then emits holds at frame end using the same revalidation
rule as keyboard holds. Mouse-stop compatibility is derived from neutral frame
state/timing, never from DirectInput timestamps.

Keyboard scancodes, layout-independent bindings, UTF-8 text input, composition,
and their callback ordering are unchanged by this migration.

## Stable binding compatibility

DirectInput supplied constants, not the persistence contract. A small
project-owned input-code header will hold the explicit numeric values used by
existing saves, configuration, scripts, console commands, UI labels, and C++
callers. Existing script/config-visible names such as `kW` and `mouse1` keep
their current values and Latin physical-key display names. Source-compatible
`DIK_*`, `DIMOFS_*`, and `MOUSE_*` spellings may remain as project-owned aliases
while engine call sites are migrated; they must not require `dinput.h` or a
DirectInput library.

SDL scancodes and buttons translate explicitly into these stable values.
Layout-dependent keycodes are not accepted as binding identities. SDL mouse
buttons map deterministically to the existing zero-based legacy button range;
motion and wheel normalization are centralized in the translator and pinned by
tests so callback behavior cannot drift between platforms.

## SDL mouse ownership

`PlatformRuntime` exposes only renderer-independent mouse operations and state:

- requested cursor policy: normal, window-confined, or relative;
- mouse capture/grab for active interaction;
- cursor visibility;
- client-relative cursor position query; and
- client-relative cursor warp.

The SDL backend implements those operations with SDL3 window APIs, including
`SDL_SetWindowRelativeMouseMode`, `SDL_SetWindowMouseGrab`, `SDL_CaptureMouse`,
`SDL_GetMouseState`, and `SDL_WarpMouseInWindow`. Engine input and UI code use
this contract instead of `GetCursorPos`, `ScreenToClient`, `ClipCursor`,
`GetSystemMetrics`, or an `HWND`. The backend remembers the requested policy so
focus transitions can suspend and restore it consistently.

On focus loss, the ordered input stream releases every held key and mouse
button, clears accumulated motion/wheel state, stops text input, and disables
relative mode/capture/grab. No held input may survive a workspace switch. On
focus gain, SDL state is not sampled to synthesize presses; the requested
cursor policy is restored only when the engine activation lifecycle permits
input delivery, and subsequent SDL events establish new held state.

The Win32 native-window bridge remains only at the typed R4/DX11 renderer
boundary. R5 and input initialization must not request or assert an `HWND`.

## DirectInput deletion boundary

The implementation removes from first-party engine input code:

- `dinput.h`, `DIRECTINPUT_VERSION`, and DirectInput capability/device structs;
- `IDirectInput8` and mouse-device ownership;
- `DirectInput8Create`, device creation, data formats, cooperative levels,
  buffer properties, polling, reacquire, and unacquire paths;
- compatibility acquisition methods whose only behavior was DirectInput;
- the `dinput8` link dependency and input-specific HWND assertions; and
- DirectInput-backed console buffer settings that no longer control anything.

Legacy receiver interfaces and persisted numeric input identities remain. They
are compatibility consumers of the neutral SDL path, not alternate backends.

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
edge button state, accumulated motion/wheel values, hold callbacks, focus-loss
release, focus-regain policy restoration, and cursor-operation delegation. The
source migration contract rejects DirectInput headers, types, creation/polling/
acquisition calls, `dinput8` linkage, Win32 cursor APIs in touched input seams,
and any input-side native-window requirement. Local build and runtime smoke are
the final evidence; tests do not substitute for mouse interaction in the game.

## Non-goals

- Controller, joystick, haptics, or gamepad migration.
- R4 or R5 renderer behavior beyond removing input's HWND dependency.
- A broader platform-API census outside the input and cursor seams touched here.
- Renaming every legacy input constant or changing persisted/script-visible
  bindings.
- New dependencies, a reusable migration framework, or changes to game scripts
  and gamedata.
