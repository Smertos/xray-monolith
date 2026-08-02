# R5 Loading-Screen Render-Graph Design

## Objective

Render the complete R5 loading screen through the graph-owned UI draw stream
during real content loading. Preserve the established loading-screen
composition and reach the loaded game without reopening any legacy Vulkan
render pass or adding a loading-specific render graph.

The observable proof is a direct-save launch that repeatedly presents the
loading splash, progress, text, and level logo through `main_ui`, reports the
graph-only execution markers, auto-dismisses the loading confirmation, and
reaches the currently expected graph-only gameplay frame without Vulkan
validation errors.

## Scope

This is a bounded loading-screen integration slice on top of the existing
graph-only frame design. It includes:

- the special `CApplication::LoadDraw` frame lifecycle;
- R5 loading-screen packet submission and composition order;
- reuse of `builtin.draw_stream.ui` and the existing `main_ui` node;
- the two existing frames-in-flight;
- loading resource lifetime across load begin, device teardown, and level-logo
  changes;
- a real Anomaly direct-save smoke test.

It excludes:

- a separate loading graph or `loading_ui` graph node;
- JSON conditionals for menu, loading, or gameplay modes;
- new shader recipes or general R4 UI-recipe support;
- world, HUD-world, lighting, shadow, and post-processing rendering;
- loading-screen asset or layout redesign.

Blank world rendering after the load remains an accepted temporary result.
Engine UI which is submitted after loading remains visible through the same
graph-owned UI stream.

## Chosen Approach

Loading is a producer mode of the existing UI stream, not a render-graph
topology mode.

`CApplication::LoadDraw` already performs the required frame boundary:

```text
Device.Begin()
  -> R5ApplicationRender::load_draw_internal()
       -> VulkanCore::record_ui_draw(...)
Device.End()
  -> execute active graph
       -> main_ui consumes builtin.draw_stream.ui
       -> present consumes main_ui.color
```

The loading producer therefore submits ordinary `UiDraw` packets between the
same `Device.Begin` and `Device.End` used by other graph-owned UI frames. The
current frame-in-flight slot owns copied vertex and index data. At
`Device.End`, the active graph consumes that slot's packets in submission
order. No packet retains stack memory from `draw_quad`, and no loading packet
survives into the next use of the slot.

The production graph remains:

```text
main_ui -> bootstrap_frame -> builtin.frame.present
```

There is no graph reload when loading begins or ends. Content loading must not
be coupled to render-graph compilation, shader compilation, descriptor-layout
replacement, or Vulkan pipeline construction beyond the UI resources already
created by `R5ApplicationRender::LoadBegin`.

## Alternatives Rejected

### Separate `loading_ui` node

A second work-driven UI node would consume the same packet type with the same
pipelines and attachment behavior. Selecting between it and `main_ui` would
add graph conditions while expressing no new GPU dependency. It would also
risk clearing or drawing the same target twice.

### Separate loading render graph

Switching active graph generations during loading would make content-loading
progress depend on graph publication and Vulkan resource replacement. Loading
is precisely where the renderer should retain its already-materialized graph.
The approach adds failure modes without changing the desired output.

### Legacy immediate loading pass

Reintroducing a Vulkan render pass around `LoadDraw` would violate graph-only
frame ownership and create two possible owners for the swapchain frame. There
must be no loading-only legacy fallback.

## Composition Contract

UI packets are blended and executed in submission order. The loading atlas
contains both the opaque splash and the narrow progress strip. The intended
composition relies on ordering rather than depth:

1. Submit the visible portion of the progress strip.
2. Submit the large loading splash over it.
3. Submit widescreen side panels when required.
4. Submit loading header, tip number, and wrapped tip text.
5. Submit the optional level-specific logo.

The progress strip is intentionally submitted before the splash. Transparent
or perforated regions in the splash determine which part of the strip remains
visible. Submitting the strip afterward makes it appear through regions where
the established composition expects the splash to mask it.

The slice preserves the existing geometry, aspect-ratio rules, atlas texture
coordinates, colors, source-alpha blending, and level-logo placement. It does
not sort or batch these UI packets.

At zero progress, the producer omits the zero-width strip. Progress values are
clamped to `[0, 1]`; non-finite values become zero. Missing optional level-logo
resources omit only the logo. Canonical loading atlas and side-panel creation
remain required by `LoadBegin`.

## Frame and Resource Lifetime

`CApplication::LoadDraw` may run repeatedly from two engine paths:

- while queued loading events are processed by `CRenderDevice::on_idle`;
- synchronously when `CApplication::LoadStage` advances a loading stage.

Each successful `Device.Begin` produces one independent graph frame. A failed
or skipped begin records no UI packets and does not call `Device.End`, matching
the existing device contract.

R5 retains two frames in flight. Loading packets and dynamic upload allocations
remain isolated per frame slot. A slot is cleared only after its fence has
completed. The graph and UI pipelines remain materialized across loading
frames.

`R5ApplicationRender::LoadBegin` recreates the canonical loading atlas and side
panels and restores a retained level-logo name when present.
`destroy_loading_shaders` and `KillHW` release those textures. `setLevelLogo`
replaces only the optional logo and retains its logical name. This slice does
not change these ownership boundaries unless runtime evidence exposes a
specific lifetime failure.

## Error Handling

- An absent or unexecutable active render graph fails the frame. Loading never
  selects a legacy render-pass fallback.
- Canonical loading-resource initialization remains a hard engine assertion;
  silently displaying an empty loading screen is not acceptable.
- A zero-sized swapchain extent skips loading packet generation for that frame.
  Normal swapchain recovery remains responsible for producing a later frame.
- Invalid UI resources or upload exhaustion reject the affected packet through
  existing `record_ui_draw` diagnostics. They do not record partial geometry.
- A graph execution, submission, or present failure follows the existing R5
  frame failure path.
- Failed render-graph or shader hot reloads retain the last valid active graph
  generation; they do not interrupt loading with an invalid candidate.

No new fallback, loading-specific synchronization system, or reusable test
infrastructure is introduced.

## Implementation Boundary

The expected production edit is confined to the R5 loading producer:

- reorder the existing loading-screen submissions to satisfy the composition
  contract;
- retain the existing geometry calculations and resource interfaces;
- do not modify production graph JSON or graph execution selection unless
  runtime evidence disproves the verified `LoadDraw`-to-`main_ui` path.

If runtime testing shows that loading packets do not reach `main_ui`, stop and
reassess the frame boundary instead of creating a second graph path. That
result would contradict the current source path and materially change this
design.

## Validation

Static review must confirm:

- `CApplication::LoadDraw` encloses loading submission in one
  `Device.Begin`/`Device.End` pair;
- R5 loading quads enter `VulkanCore::record_ui_draw`;
- `record_ui_draw` copies transient geometry into the current frame slot;
- `main_ui` consumes `builtin.draw_stream.ui` in submission order;
- `Device.End` executes the active graph with no legacy fallback;
- the production graph remains unchanged.

Build and automated validation must include:

- the native R5 test suite;
- a native R5 Vulkan build;
- a MinGW R5 Vulkan build;
- no new engine warnings attributable to this slice.

Runtime validation uses only
`_build/runtime/anomaly-smoke/`. The built executable is staged there, and
repository gamedata is repacked only if this slice changes gamedata. The
canonical `/extra/Games/Anomaly/` tree remains read-only.

The direct-save smoke launch must verify:

- loading background, side panels, progress, text, and level logo are visible
  at the expected stages;
- the progress strip is masked by the splash in the established order;
- multiple loading frames present rather than freezing on one frame;
- `XRAY_R5_GRAPH_ONLY` and `XRAY_R5_RENDER_GRAPH` markers appear;
- `Loading screen confirmation auto-dismissed` appears;
- the game reaches its loaded state and can shut down cleanly;
- no Vulkan validation, descriptor, synchronization, rendering-scope, or
  lifetime error appears.

At least one loading-screen screenshot and the matching log are retained as
runtime evidence. If loading completes too quickly for a reliable screenshot,
the validation may use an existing engine loading breakpoint or bounded
capture loop, but must not modify the canonical game tree or add production
delay code.

## Stop Condition

The slice is complete when a real direct-save load repeatedly renders the full
loading composition through the active graph, auto-dismisses the confirmation,
reaches the loaded game, and shuts down without R5 validation errors. The
production graph has no loading-specific node, and no legacy Vulkan rendering
command is re-enabled.
