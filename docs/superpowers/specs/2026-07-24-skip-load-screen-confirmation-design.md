# Skip load-screen confirmation design

## Objective

Make automated R5 smoke runs continue past the single-player
`Press any key to continue` gate without timing-based synthetic input, while
leaving normal launches unchanged.

## Interface

- Runtime command-line flag: `-skip_load_screen_confirmation`
- Stable readiness log: `* Loading screen confirmation ready`
- Stable automatic-action log:
  `* Loading screen confirmation auto-dismissed`

## Behavior

`CGamePersistent::game_loaded()` already creates the `game_loaded`
`CUISequencer` and binds its destruction to
`CGamePersistent::update_game_loaded()`. Once the prompt callback has run, a
flagged launch calls `CUISequencer::Stop()`. This is the same sequencer
continuation path used by accepted keyboard input; it destroys the sequencer
and invokes the existing bound continuation.

The readiness marker is emitted whenever the interactive confirmation gate is
created, regardless of whether automatic dismissal is enabled. Without the
flag, no behavior changes.

## Validation

1. Build the R5 executable.
2. Launch the detached smoke process with the new flag.
3. Select the canonical save.
4. Monitor the log for both stable markers.
5. Capture the game window two seconds after the automatic-action marker.
6. Confirm a launch without the flag still waits for user input.
