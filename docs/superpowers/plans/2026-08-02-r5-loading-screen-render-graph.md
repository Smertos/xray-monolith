# R5 Loading-Screen Render Graph: Implementation Plan

Status: approved design ready for execution.

Date: 2026-08-02

Approved design: `8931b66f`,
[`2026-08-02-r5-loading-screen-render-graph-design.md`](../specs/2026-08-02-r5-loading-screen-render-graph-design.md).

## Objective and stop condition

Restore the established R5 loading-screen composition while proving that every
loading frame is rendered by the existing graph-owned `main_ui` stream. Stop
when a real direct-save launch shows the loading screen, reaches the loaded
game, auto-dismisses the confirmation, and shuts down without Vulkan validation
errors or legacy render-pass execution.

## Execution rules

- Keep the production graph and its JSON unchanged.
- Keep two frames in flight and the existing UI packet lifetime unchanged.
- Do not add a loading-specific graph, node, shader recipe, fallback, delay, or
  test framework.
- Preserve the loading geometry and resources; change only submission order
  unless runtime evidence exposes a specific lifecycle defect.
- Serialize builds through `tools/run-heavy --` with at most four build jobs.
- Launch only from `_build/runtime/anomaly-smoke/`; keep
  `/extra/Games/Anomaly/` read-only.

## Step 1: restore loading composition order

### Changes

- Move the existing progress-strip submission before the splash/background in
  `R5ApplicationRender::load_draw_internal`.
- Leave background, side-panel, text, and optional level-logo submissions in
  their established relative order.
- Preserve progress clamping, aspect-ratio geometry, texture coordinates,
  blending, and resource interfaces.

### Evidence

- Source review shows `progress -> background -> side panels -> text -> logo`.
- `git diff --check` passes.
- The production graph assets are unmodified.

## Step 2: automated and build validation

### Validation

- Run the native R5 test suite.
- Build the native R5 Vulkan target.
- Build the MinGW R5 Vulkan target.
- Attribute any warnings and confirm this slice introduces no new warning.

No new isolated unit seam is introduced for this ordering-only change: the
meaningful regression discriminator is source-alpha composition in a real
loading frame, which is covered by the runtime smoke.

## Step 3: direct-save runtime smoke

### Validation

- Ensure no earlier test game is running before launching.
- Stage the newly built executable in the disposable smoke root.
- Reuse the existing gamedata archive because this slice changes no gamedata.
- Launch the canonical direct-save command with loading-confirmation
  auto-dismissal.
- Capture at least one loading frame with a bounded screenshot loop if needed.
- Verify graph-only and graph-execution markers, confirmation auto-dismissal,
  loaded-state transition, no Vulkan validation/fatal errors, and clean
  shutdown.
- Inspect the screenshot for correct progress masking and complete loading
  composition.

## Step 4: review and commit

- Review the implementation against repository standards and the approved
  design in the primary session; repository policy forbids unrequested
  subagents.
- Remove any temporary capture or diagnostic artifacts from tracked source.
- Re-run focused validation after any review fix.
- Commit the production change and report exact build, test, screenshot, and
  log evidence.
