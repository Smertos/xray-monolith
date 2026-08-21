# R5 Graph-Owned Cascaded Sun Shadows Design

## Objective

R5 must render stable outdoor sun shadows through the active Vulkan render
graph. The implementation must preserve the useful behavior of R4's three sun
cascades while it uses R5 scene records, GPU culling, indirect draws,
Synchronization2, and VMA-owned graph resources.

This is the next bounded shader-roadmap slice. After this slice passes its stop
condition, the roadmap selects the next dependency. The user does not need to
choose individual shader files.

## Visible result

Buildings, terrain, trees, foliage, fences, detail objects, and LOD geometry
must block direct sunlight. Nearby shadows must have more detail than distant
shadows. Cascade transitions must not show a hard moving line. Shadow edges
must not crawl when the camera moves slowly.

If shadow data is unavailable, the sun remains unshadowed. A missing or empty
shadow resource must not make the frame black.

## R4 reference contract

R4 uses three sun cascades. The default coverage sizes are 20, 40, and 160
meters. Each cascade builds a light-space orthographic projection, finds its
casters, snaps the projection to the shadow texel grid, renders a depth map,
and accumulates direct sunlight for that range.

R4 has separate normal and translucent shadow work. It can also render detail
grass into a limited number of cascades. These behaviors constrain R5:

- use three cascades with 20, 40, and 160 meter defaults;
- stabilize each projection against shadow texels;
- cull casters independently for each cascade;
- preserve alpha-tested silhouettes for foliage and fences;
- limit detail grass by cascade and quality setting;
- use a cascade-dependent depth bias;
- blend or overlap cascade transitions.

R5 does not copy R4's CPU draw-graph traversal or its sequential Direct3D
accumulation passes.

## Selected architecture

### Cascade data

A focused `R5SunCascades` module builds three light-view-projection matrices
from the current camera, projection, sun direction, and cascade settings. It
fits each orthographic projection to its camera-frustum slice and snaps the
light-space center to the cascade texel size.

The gameplay snapshot publishes a separate `R5GpuSunShadowData` record. It
contains:

- three light-view-projection matrices;
- three camera-range boundaries;
- three inverse shadow-map extents;
- three depth biases;
- transition widths;
- a validity mask.

Sun-shadow data remains separate from `R5GpuFrameData`. This keeps the common
frame ABI focused and lets shadow data change without enlarging every shader's
frame record.

### Shadow resources

The first implementation uses graph-owned 2048, 1536, and 1024 square depth
images for the near, middle, and far cascades. The graph allocates transient
images per frame in flight, so equal 2048 images would use 96 MiB. The tiered
set uses 58 MiB across two frames and preserves the highest near-cascade detail.

The preferred depth format is the renderer's supported sampled depth format.
The total default allocation must not exceed 64 MiB. Allocation and retirement
use the existing VMA-backed render-graph resource path.

### GPU caster culling

Each cascade has one compute cull node. It reads the current gameplay draw,
instance, geometry, and material records. It tests draw bounds against the
cascade light frustum and writes compact indirect streams.

Each cascade produces two streams:

- opaque casters;
- alpha-tested casters.

Opaque and alpha-tested work stay separate. Opaque depth rendering does not
need a fragment shader. Alpha-tested rendering samples the existing base
texture and applies the material alpha reference.

The culler applies conservative size and distance rejection. Tree, terrain,
rigid, alpha-tested, LOD, and enabled detail families participate. Detail grass
is limited to the configured near cascades. Skinned casters join only after the
skinned gameplay node becomes active.

### Shadow rendering

One vertex-pulled HLSL family renders all active caster geometry. It uses the
same GPU geometry, instance, draw, and material records as the gameplay rigid
path. A cascade constant selects the correct light-view-projection matrix.

Each depth image is cleared to the fully lit depth value before its caster
draws. The graph records the required compute-to-indirect, shader-read,
depth-write, and depth-to-sampled Synchronization2 transitions. The path must
not wait for the device or queue to become idle.

### Deferred sunlight

`r5/lighting/deferred_light.hlsl` reconstructs world position from scene depth.
It selects a cascade from camera distance, transforms the position into that
cascade, and filters the stored depth. It samples two cascades only inside a
transition band.

The first filter is a small comparison-PCF kernel. Shadow visibility multiplies
only the direct sun term. Ambient, hemisphere, emissive, and local lights remain
unchanged.

The shader treats an invalid cascade, an out-of-bounds coordinate, and clear
depth as fully lit.

## Frame order

The active gameplay graph orders the work as follows:

1. Publish the gameplay scene and sun-shadow constants.
2. Cull casters for the three cascades.
3. Render opaque and alpha-tested depth for each cascade.
4. Cull and render the normal gameplay G-buffer.
5. Run deferred lighting and sample the completed cascade depths.
6. Continue with sky, clouds, tone mapping, weather, UI, and presentation.

The old `record_sun_light()` subpass path remains inactive. Graph-only frame
ownership must not be weakened to revive it.

## Performance contract

The implementation must include GPU timestamps for:

- each cascade cull;
- each cascade depth pass;
- deferred shadow sampling;
- total sun-shadow GPU time.

The existing `rs_stats` R5 section reports the last completed frame rather than
a long running average.

Default-quality guardrails are:

- no CPU traversal of the full level for each cascade;
- no fragment shader for opaque casters;
- texture sampling only for alpha-tested casters;
- no detail grass in cascades outside its configured limit;
- no more than two cascade samples per shaded pixel;
- no queue-idle or device-idle synchronization;
- no more than 64 MiB of default shadow-depth storage;
- target total sun-shadow GPU time of 3 ms or less in the selected native smoke
  scene on the current test machine.

If the first runtime pass exceeds the time target, profiling evidence chooses
the correction. Allowed corrections include caster-size thresholds, detail
limits, shadow resolution tiers, a smaller PCF kernel, or cascade update
frequency. The implementation must not guess at an optimization before node
timestamps identify the expensive stage.

## Failure behavior

Graph parsing, shader compilation, resource creation, and pipeline creation use
the existing stage-then-publish behavior. A failed graph replacement keeps the
previous active graph.

Per-frame empty caster streams are valid. They produce cleared, fully lit
shadow images. Invalid matrices or a disabled sun clear the validity mask and
skip shadow work.

No failure path may silently sample uninitialized depth memory.

## Validation

Focused automated tests cover:

- cascade split defaults and validation;
- stable matrix output under sub-texel camera movement;
- matrix changes after a full-texel camera movement;
- CPU and HLSL `R5GpuSunShadowData` layout parity;
- shadow graph parsing, shader compilation, and reflection;
- opaque and alpha-tested indirect-stream contracts;
- depth-resource extents and lifetime;
- Synchronization2 barriers from cull to draw and depth write to sampling;
- cascade selection, transition blending, invalid-data fallback, and
  out-of-bounds fallback;
- graph order before deferred lighting;
- GPU timing names exposed to `rs_stats`.

After focused tests, build native `AnomalyR5` through `tools/run-heavy` with at
most four compiler jobs. Use the disposable Anomaly smoke copy for runtime
validation.

The runtime pass uses a daylight save with buildings, terrain, trees, foliage,
and a fence. It must show:

- correctly directed sun shadows;
- shaped alpha-tested shadows instead of solid quads;
- no visible cascade cutoff while walking and turning;
- no obvious shadow shimmer during slow movement;
- recorded per-node and total GPU times;
- no Vulkan validation or synchronization-validation errors;
- no crash, fatal signal, or graph-recording failure.

Stop the game after the runtime test.

## Deferred R4 sun features

This slice does not add:

- translucent or colored sun shadows;
- cloud sun masks;
- sun shafts or volumetric sunlight;
- min/max shadow-map acceleration;
- local-light or flashlight shadows;
- contact shadows;
- skinned casters before skinned gameplay activation;
- improved specular or material-class lighting.

These remain separate roadmap entries or later refinements. Their absence keeps
this slice `Partial` rather than parity-proven.

## Stop condition

Stop when focused tests pass, the serialized native build succeeds, the
daylight gameplay smoke passes validation, alpha-tested and stable cascade
behavior are captured, the measured default total is at or below 3 ms, the
roadmap records the evidence, and the game process is stopped.
