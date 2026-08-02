# R5 Modern Gameplay Shader Corpus Design

## Status

Approved in conversation on 2026-08-02. The user explicitly authorized the
written specification to pass its review gate after self-review and requested
autonomous implementation without further confirmation prompts.

## Objective

Replace the complete R4 gameplay shader corpus with an R5-owned Vulkan shader
system designed from the start for bindless resources, GPU-driven work,
vertex/index pulling, dynamic rendering, and the modular render graph.

R5 may reorganize every intermediate representation, pass, attachment, buffer,
descriptor, shader file, and pipeline family. For the same game state and the
same renderer settings, its final image must preserve R4's visible behavior.

The existing rewritten R5 gameplay shaders are not reference inputs because
they are not at full R4 parity. The authoritative inputs are:

- R4 gameplay HLSL and includes;
- R4 shader recipes and ordered feature macros;
- R4 pass ordering, resources, and fixed-function state;
- R4 console variables, menu options, presets, and `user.ltx` meanings; and
- deterministic R4 captures of the final image and important intermediates.

The already working graph-owned menu, loading screen, fonts, and ordinary 2D
UI are outside this rewrite. First-person weapon geometry, scopes, PDA
surfaces, night vision, gasmask effects, and other gameplay rendering remain
inside it. SSFX is a later, separate corpus and mod project.

## Delivery Policy

The entire R4 corpus is classified and the entire R5 shader-family architecture
is fixed before production family authoring begins. Shader families are then
authored and contract-validated as coherent layers. Gameplay render-graph
integration begins only after the target corpus closes its static and ABI
gates.

This is not one universal shader. Consolidation stops where transform
algorithms, topology, output contracts, alpha/depth/blend behavior, sample
semantics, or major algorithms are incompatible.

Hot reload is milestone zero. The game must support the final shader-iteration
loop before the gameplay corpus is authored.

## Hardware and Rendering Floor

The required R5 path uses:

- Vulkan 1.3;
- dynamic rendering;
- synchronization2;
- descriptor indexing;
- buffer device address;
- timeline-safe resource retirement;
- indirect-count drawing;
- two frames in flight;
- GPU culling and draw classification; and
- shader vertex and index pulling from mega-buffers.

Mesh shaders and ray tracing are not dependencies. They may be optional
alternative executors later.

## Settings Compatibility

R4's complete user-facing renderer configuration is an external compatibility
contract. R5 accepts the same:

- console-variable names;
- `user.ltx` keys and values;
- menu options and token lists;
- numeric ranges, defaults, and clamping;
- presets and quality levels;
- restart or reload requirements; and
- interactions between settings.

No existing R4 option may become a silent no-op. The same configuration file
must remain usable when switching between R4 and R5.

Every shader-affecting setting receives a migration-ledger record containing:

- exact R4 identity and accepted values;
- R4 C++ consumers, recipes, macros, and shaders;
- visible behavior;
- R5 runtime, material, specialization, pipeline, or graph representation;
- affected shader families;
- rebuild scope; and
- parity scenes which discriminate its values.

R5 classifies settings as follows:

- cheap numeric adjustments use frame/view constants;
- per-material features use bindless material flags;
- expensive algorithm choices use specialization or family variants;
- raster, depth, blend, topology, and MSAA choices use pipeline keys; and
- attachment, history, or resolution changes use graph-resource variants.

Only variants required by the active configuration need to be resident.
Disabled features compile out or produce empty workloads according to their
declared structural cost without changing the setting's visible meaning.

## Shared Shader ABI

All gameplay families share one semantic ABI. A shader declares only the
resources it consumes.

```text
set 0  frame and engine state
set 1  persistent bindless scene resources
set 2  render-graph node resources
push   small execution indices only
```

### Frame and engine state

Set 0 contains current and previous camera matrices, camera position,
projection data, time, frame identity, resolution, jitter, weather, fog, wind,
environment lighting, exposure controls, and a normalized snapshot of every
R4-compatible renderer setting.

### Persistent bindless scene state

Set 1 contains indexed 2D/array/cube textures, samplers, material records,
geometry records, instances, draws, skinning palettes, lights, mega vertex and
index buffers, visible lists, and indirect workloads.

No material descriptor is rebound per draw.

### Graph-local state

Set 2 contains graph-produced sampled/storage images and buffers such as depth,
G-buffer images, velocity, shadow maps, lighting accumulation, scene color,
exposure, and history.

Node JSON remains the semantic owner of graph-local resources. Generated
contracts assign physical bindings, and structural SPIR-V reflection verifies
the shader. Reflection never invents graph edges, resource meaning, lifetime,
history, or fixed-function state.

### Draw identity and pulling

Compute shaders cull, classify, compact, and emit indirect commands into
compatible family bins. Graphics shaders resolve work through:

```text
SV_DrawID -> DrawRecord -> GeometryRecord -> InstanceRecord -> MaterialRecord
```

The vertex shader uses the indirect vertex ID to load an index from the mega
index buffer and then loads required attributes from the mega vertex buffer.
Geometry records describe offsets and formats for position, normals, tangents,
UVs, colors, lightmap coordinates, bones, weights, and vegetation data.

Rigid, skinned, vegetation, terrain, and first-person HUD transforms remain
distinct implementations but share the same scene tables and pulling helpers.
Current and previous transforms are available for temporal effects.

### Material records

Materials store indices and parameters rather than pipelines. Their semantic
fields include base/normal/detail/detail-normal/lightmap/emissive/environment
textures, samplers, alpha mode and reference, detail scale, parallax controls,
R4 gloss/specular behavior, hemi/AO/emissive controls, and compatible feature
flags.

Ordinary surface differences become runtime material flags. Blend/depth mode,
major parallax algorithm, tessellation, output contract, topology, and other
materially different control flow remain family or pipeline classifications.

### Surface and G-buffer semantics

R5 defines a shared semantic `SurfaceData` containing albedo/opacity,
world-space normal, R4-compatible gloss/specular response, hemi, AO, emissive,
motion inputs, and material classification.

Dedicated encode/decode helpers map semantic surface data into a modern
physical G-buffer selected after precision and bandwidth analysis. Lighting
never depends directly on the physical packing. Modernization does not replace
R4's visible lighting response with generic PBR.

Push constants contain only small pass/frame/table indices. They never carry
per-object matrices, materials, or texture bindings.

## Manual Synchronous Hot Reload

Hot reload is the first production milestone. It uses no file watcher and no
background compiler queue.

R5 exposes:

```text
r5_reload_shaders
r5_reload_render_graph
```

Fresh R5 controls bind:

```text
F6  r5_reload_shaders
F8  r5_reload_render_graph
```

Existing user customizations are not overwritten. The commands remain
rebindable through the normal `bind_console` mechanism.

On either command, R5 logs the request, stops producing new frames, performs
the complete reload attempt, publishes or rejects the candidate, and resumes.
The last presented frame may remain visible during compilation.

Shader reload rereads active R5 shaders and includes through the layered VFS,
so loose `gamedata/shaders/r5/**` overrides win. It recalculates dependency
hashes, recompiles affected active families, validates SPIR-V and reflection,
creates replacement pipelines, and publishes at a frame boundary. A shader
reload which changes the graph ABI is rejected with a diagnostic directing
the developer to graph reload.

Graph reload rereads the root/node JSON documents, shader contracts, sources,
resource and synchronization plans, layouts, and pipelines. It stages a
complete replacement generation.

Old shader, pipeline, layout, and graph resources retire only after both
frames-in-flight can no longer reference them. A candidate has only two
outcomes: complete publication or no state change. Compilation, SPIR-V,
reflection, pipeline, or graph errors retain the prior generation.

Mandatory logs include request type, active generation, start, changed source
count, affected families, publication generation, elapsed time, and precise
source/compiler/ABI diagnostics on rejection. There is no busy or queued
state because execution is synchronous.

Phase-zero acceptance requires both F6 and F8 to be exercised inside a loaded
save with request and publication markers in the game log. An invalid edit
must demonstrate rejection and retained rendering.

## Corpus Ownership and Layout

Raw R4 sources live only in a reproducible reference snapshot:

```text
_build/r5-shader-migration/
  r4-reference/shaders/r3/
  r4-reference/extraction-manifest
  analysis/include-closures/
  analysis/recipe-associations/
  analysis/setting-dependencies/
  analysis/wrapper-groups/
  analysis/reports/
```

The snapshot is refreshed from canonical read-only Anomaly content through a
serialized heavy operation. Original names, spelling, case, separators, and
content remain unchanged. The extraction manifest records archive/source
provenance and hashes.

Only new R5-owned shaders enter the production VFS:

```text
gamedata/shaders/r5/
  common/{abi,math,sampling,surface,vertex_pulling,transforms,reconstruction}/
  compute/
  depth/
  shadow/
  geometry/
  lighting/
  atmosphere/
  forward/
  effects/
  post/
  fluid/
  rendergraphs/
```

Stable paths allow mods and developers to override existing R5 shader files
through loose gamedata. Mods are not expected to add new runtime recipes or
manifests.

## Completeness Ledger

A tracked, non-runtime ledger maps the complete R4 corpus. It is an audit
artifact, not a renderer manifest.

Each source or recipe association records original path/hash, stage/entry,
actual include closure, recipe path/function/line, ordered macros,
fixed-function state, resources, outputs, settings dependencies, duplicate or
wrapper group, target R5 family/entry, distinguishing behavior, modern
replacement rationale, structural variants, parity captures, and status.

Statuses are:

```text
unclassified
mapped
authored
compile-valid
ABI-valid
integrated
parity-proven
excluded-with-evidence
```

The corpus cannot close while any extracted stage, `.s` association,
reachable R4-created identity, ordered feature macro, shader-affecting console
setting, or fixed-function distinction is unreconciled. Source gaps must be
resolved through the VFS or explained with evidence. Compilation/cache hits
never imply parity.

## Shader-Family Taxonomy

### GPU work generation

New compute families perform instance/frustum/occlusion culling, depth-pyramid
construction, LOD selection, family/material classification, compaction,
indirect generation, and light-list construction.

### Depth and shadows

Families cover rigid, masked, skinned, vegetation, HUD, directional-shadow,
and local-shadow work. Opaque and masked work remain separate. Shared transform
helpers guarantee identical deformation between visible and shadow passes.

### Deferred geometry

Families cover rigid/static surfaces, skinned characters, vegetation/trees/
grass, terrain, LOD/impostors, first-person models, and deferred particles.
Flat/normal/detail/lightmap/emissive/ordinary-parallax differences generally
use material flags. Steep parallax and tessellation remain separate variants.
Legacy `_0` through `_4` skin permutations disappear.

### Deferred lighting and AO

Families cover directional sun, punctual point/spot lights, shadowed and
unshadowed modes, emissive, indirect/hemi/ambient, volumetric lights, and
light-plane/glow work. SSAO, HBAO, HDAO, and reachable SSDO remain distinct
algorithms with shared reconstruction helpers.

### Forward, environmental, and atmosphere

Families cover sky, clouds, water modes, transparent/self-lit/environment
models, particle blend modes, wallmarks/decals, rain/wetness, sun/flare/
lightning effects, portals, scopes/PDA surfaces, distortion, fog, sun shafts,
weather, and volumetrics.

### Composition and post

Families cover deferred composition, exposure/luminance, bloom, tone mapping,
color mapping/LUT, AA/MSAA/SMAA behavior, DOF/bokeh, blur/effectors, night
vision, gasmask/rain overlays, sun-shaft composition, distortion resolve, and
final scene output before graph-owned UI. Fullscreen vertex wrappers collapse
to a common fullscreen-triangle implementation.

### Fluids

The fluid family shares resource/grid helpers but retains distinct advection,
vorticity, divergence, pressure, projection, obstacle, ray-data, raymarch, and
fire/smoke entry points.

### Consolidation boundary

A difference is a material/runtime flag only when it preserves stage
interfaces, outputs, topology, depth/blend behavior, resource class, and
comparable control flow. Transform algorithm, output contract, alpha/depth/
blend semantics, topology/tessellation, major parallax, shadow/sample behavior,
and genuinely different lighting/post algorithms remain distinct.

The planning range is approximately 38-54 semantic source families. Exact
family, entry-point, and pipeline counts are ledger results rather than quotas.

## Authoring and Integration Sequence

1. Implement and validate synchronous shader/graph hot reload and F6/F8.
2. Refresh the immutable R4 reference snapshot and extraction manifest.
3. Build the complete source/recipe/setting/fixed-state ledger.
4. Freeze and validate the shared ABI through representative entry points.
5. Author GPU work-generation shaders.
6. Author depth, shadow, and complete surface/transform families.
7. Author lighting, AO, atmosphere, forward, weather, and effect families.
8. Author composition, post-processing, and fluid families.
9. Close every shader-only compile, SPIR-V, ABI, settings, and reload gate.
10. Integrate graph-visible layers: visibility/depth, G-buffer, lighting,
    shadows/AO, atmosphere, forward/effects, post, HUD gameplay, and fluids.
11. Prove each layer against deterministic R4 captures before later layers can
    conceal errors.

Every legal structural settings variant compiles exhaustively. Numeric runtime
settings test minimum/default/maximum values; token settings test every token;
interaction tests cover declared dependencies rather than the unrelated
Cartesian product.

## Validation and Parity

Shader-only validation includes DXC, SPIR-V validation, reflection, stage
interfaces, settings coverage, ABI versioning, loose VFS overrides, manual
reload, static R4 algorithm comparison, and ledger reconciliation. A shader at
this stage is `ABI-valid`, not `parity-proven`.

The R4 reference suite uses fixed saves/cameras for exterior day/night,
interiors, terrain/grass/trees/LODs, skinned characters, first-person weapons,
shadow stress, water, rain/wetness, transparency/wallmarks, particles/fluids,
sky/weather/fog, shafts/volumetrics, PDA/scopes/overlays, exposure/bloom/
tonemap, every AO and AA mode, DOF, night vision, gasmask, and effectors.

Each capture records save hash, camera, time/weather, complete console state,
resolution, warm-up frames, final output, useful intermediate attachments, and
R4 shader/pipeline identities.

Deterministic output is compared directly. Temporal/stochastic cases freeze
inputs and warm histories where possible, compare semantic intermediates and
numerical image metrics, and require manual classification of remaining
differences. Tolerances may cover unavoidable numerical noise only; missing or
altered visible behavior is failure.

Final acceptance requires every ledger row to be `parity-proven` or
`excluded-with-evidence`, every R4 option and preset to work through its
existing identity, both hot-reload bindings to work inside a loaded save,
failed reload retention, validation-clean Vulkan execution, safe two-frame
retirement, no legacy gameplay command recording, level/save/weather/settings
stress playtests, and equivalent Linux/Windows results within the numerical
policy.

## Error Handling

- Extraction or corpus mutation invalidates publication until hashes reconcile.
- Missing/unresolved source remains a ledger failure, not an assumed exclusion.
- Shader/ABI/graph candidates publish atomically or retain the prior generation.
- Invalid indirect, material, geometry, or resource indices are diagnosed and
  rejected during development rather than sampling arbitrary memory.
- Pipeline or descriptor incompatibility is a compile/materialization error.
- Device loss remains a renderer fatal path and is not disguised as reload
  rejection.
- No pink shader, stub shader, legacy pass, or partial family generation is a
  production fallback.

## Stop Condition

This program is complete when the modern graph-owned R5 gameplay renderer
produces the same visible output as R4 for the same supported game state and
complete R4 settings surface; every shader is R5-owned, bindless/GPU-driven
work is active, manual F6/F8 reload is transactional and proven, all ledger
rows close, Vulkan validation is clean, and extended Linux/Windows playtests
execute no legacy gameplay rendering path.
