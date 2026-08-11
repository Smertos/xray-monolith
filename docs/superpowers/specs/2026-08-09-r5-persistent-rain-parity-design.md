# R5 Persistent GPU Rain Parity Design

## Objective

R5 must reproduce the captured base R4 rain path while it keeps simulation,
collision, culling, and resource ownership on the GPU. The captured R4 path had
SSFX rain disabled. SSFX refraction is not part of this work.

One tree branch must hide only the rain below that branch. Rain beside the
branch must remain visible.

## R4 reference contract

The base R4 renderer keeps a maximum of 2,500 drops. Each drop has a position,
direction, speed, lifetime, impact point, and one of two texture orientations.

The captured full-density weather used these values:

- 2,500 live drops
- approximately 450 to 550 camera-visible drops at the fixed reference camera
- a 15-meter source width, sampled as plus or minus 7.5 meters on each axis
- a source plane 20 meters above the camera
- a maximum travel distance of 30 meters
- a 5-meter forward camera offset
- a 5-meter streak length
- a 0.30-meter streak half-width
- speeds from approximately 20 to 40 meters per second, with an average near
  28.8 meters per second in the captured weather
- a 0.3-second splash lifetime
- a 50-percent splash request rate on impacts

R4 renders `fx\\fx_rain` with the environment rain color. The vertex alpha is
`density * 0.5 + 0.5`. The pixel shader multiplies the texture by that vertex
color. The pass uses source-alpha blending, enables depth testing, and disables
depth writes.

R4 draws base rain after the scene's first tone-map/combine operation. Later
LDR effects can still process it. R4 does not apply a rain-specific fog square,
near-camera fade, soft-intersection fade, random width, or random opacity.

## Selected frame order

R5 will keep separate streak and splash overlays. It will change their
composition point to match base R4:

1. Render and light the gameplay scene.
2. Render the sky and clouds.
3. Tone-map the scene into an LDR scene-color image.
4. Render rain streaks and splashes into transparent overlays.
5. Composite the overlays over the tone-mapped scene.
6. Apply later LDR effects when those effects exist.
7. Composite the UI and write the swapchain image.

The current fullscreen shader will be split. A graph-owned tone-map node will
own exposure and filmic mapping. The final fullscreen node will only composite
the UI and write the presentation target.

The rain overlays store premultiplied accumulated RGB because their pipelines
use conventional source-alpha blending over a cleared transparent target. The
rain composite will keep the corresponding premultiplied `over` operation.

## Drop simulation

The graph will keep the persistent buffer of 2,500 drop records. Each record
contains current and previous positions, direction, speed, lifetime, impact
state, texture orientation, random seed, and graph epoch.

The speed calculation will remain:

`random(40, 80) * clamp(rawWind * 1.5, 0.5, 1.0)`

Raw normalized wind controls speed. A continuous gust can control direction and
source offset, but it must not change the captured speed contract. Simulation
delta time remains clamped so a screenshot, debugger, or RenderDoc stall cannot
advance drops by an unbounded interval.

The rain-occlusion map remains a 512 by 512 depth image over a 64-meter square.
It includes rigid, alpha-tested, tree, terrain, and LOD blockers. A drop crossing
the stored surface creates an impact. Shelter is evaluated for each drop, not
at the player position.

## Streak rendering

The streak vertex shader reads persistent drop state. Each visible drop expands
to a camera-facing quad with:

- fixed 0.30-meter half-width
- `5.0 * (density * 0.5 + 0.5)` length
- one of the two R4 texture orientations

The fragment shader outputs:

- RGB: `rainColor * textureRGB`
- alpha: `textureAlpha * (density * 0.5 + 0.5)`

The parity shader will not use random width, random opacity, near fade, squared
fog, or soft-intersection attenuation.

## Scene depth

The graph resource contract will support a read-only depth attachment. The
streak and splash nodes will bind the gameplay depth image, enable depth tests,
and disable depth writes. Their fragment shaders will stop sampling scene depth
manually.

The graph lowering must use the renderer's active depth convention and create
the required Synchronization2 image barriers. It must not copy the depth image
or wait for the device or queue to become idle.

## Visible-drop compaction

All 2,500 drops remain alive, but R5 will not submit every active record to the
graphics pipeline.

A prepare compute dispatch will reset one indirect command and its visible
count. A second compute dispatch will test each complete 5-meter streak segment
against the camera frustum. Visible records will append their drop index to a
transient buffer and atomically increment the indirect instance count.

The dispatch boundary is required. Resetting the counter in thread zero of the
culling dispatch would race with other workgroups.

The streak vertex shader will read the compacted drop index before it reads the
persistent drop record.

## Splashes

The persistent pool keeps 1,000 splash records. Half of valid impacts request a
splash. Each splash shrinks during its 0.3-second lifetime.

R5 will replace the procedural radial ring with the R4 `dm\\rain.dm` shape. The
preferred implementation loads that model through an existing asset path and
places its immutable geometry in renderer-owned GPU buffers. If the generic
model path cannot expose it safely, R5 can create one small static vertex and
index buffer from the same asset. Splash simulation remains GPU-driven.

The splash pass uses the rain color and texture, source-alpha blending,
read-only depth testing, and no depth writes.

## Lifetime and failure behavior

A level load or incompatible backend generation initializes persistent rain
state. A compatible shader reload preserves it. Level unload and renderer
shutdown release it.

Visibility indices and indirect commands are transient and reset each frame.
Zero density publishes zero rain work but retains allocated persistent buffers.

If graph compilation or publication fails, the current graph remains active.
The renderer must not silently replace read-only depth testing with a different
visibility approximation.

## Validation

Static tests cover:

- CPU and HLSL rain-record layouts
- shader compilation and reflection
- tone-map, rain-composite, UI, and presentation ordering
- read-only depth parsing, lowering, layouts, and Synchronization2 barriers
- persistent rain lifetime across compatible reloads
- transient visibility reset and indirect instance counts
- removal of sampled scene-depth descriptors from streak and splash shaders
- zero-density behavior

After focused tests, run one serialized native R5 build through
`tools/run-heavy` with no more than four compiler jobs.

Use the Anomaly smoke copy for runtime validation. Test open ground, a tree
branch, a roof, a doorway, and the basement. Wait at least one second between
screenshots because synchronous R4 screenshots temporarily collapse its visible
drop distribution.

The runtime pass must show:

- visible density comparable with the R4 reference
- local shelter occlusion without player-wide suppression
- streaks stopping at surfaces
- short splashes at impact positions
- no new Vulkan validation or synchronization-validation errors
- the expected tone-map, rain, UI, and presentation order in a GPU capture

Stop the game after the runtime test.

## Limits

This work does not add wet materials, puddles, rain audio changes, temporal
upsampling, rain-map cascades, ray queries, or SSFX rain refraction.

## Stop condition

Stop when focused tests, the serialized native build, Vulkan validation,
synchronization validation, and the runtime parity comparison pass. If a visual
comparison requires the user, report that requirement instead of claiming
completion.
