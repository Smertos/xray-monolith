# Return-Type Warning Cleanup Design

## Objective

Eliminate the native GCC `-Wreturn-type` warnings observed in the complete R5
build without making forbidden operations appear valid or inventing values that
callers do not expect.

## Usage Findings

- `CDB::non_copyable`, `SInertVal`, `CCharacterPhysicsSupport`, the knife
  predicates, `EventDeleteForClientPredicate`, `next_weapon_searcher`,
  `CSpectrCameraFirstEye`, and `CUILevelMap` are never assigned. Their ownership,
  const, or reference members make assignment invalid. The standard algorithms
  using the predicates require copying, not assignment.
- `last_hits_fetcher`, `victim_raw_kill`, and `fury_killer` are ordinary value
  types. Their hand-written assignments copy every member and should be
  defaulted.
- `Limb::SetAimGoal` has no in-tree callers and delegates to a `void`
  `SRS::SetAimGoal`.
- All thirteen `current_sort_mode()` callers immediately use its result as an
  index. Actor-menu initialization establishes the active-mode invariant by
  disabling the configured `s_all` button, so no sentinel value is safe.
- `CUIPdaWnd::OnKeyboardAction` reaches its missing-return path only while the
  PDA is hidden or for an action other than press/release. Those events must not
  be consumed by hidden PDA children.

## Changes

- Express forbidden copy construction or assignment with `= delete`, retaining
  copy construction where standard algorithms require it.
- Express valid value assignments with `= default`.
- Change `Limb::SetAimGoal` to return `void`.
- Make `current_sort_mode()` report a fatal configuration error if its invariant
  is broken, followed by a compiler-visible fallback return.
- Return `false` from the unhandled PDA keyboard path.

## Validation

Run a clean native `linux-r5-vulkan` build with at most four compiler jobs and
require no `-Wreturn-type` diagnostics. Run the native test suite afterward.
Only after the native gate succeeds may `mingw-r5-vulkan` be attempted.

The implementation stops after these observed warning sites are resolved,
validated, reviewed, and committed. Unrelated warnings and dirty-worktree
changes remain out of scope.
