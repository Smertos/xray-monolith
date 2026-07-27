# R5 Tree and LOD Fidelity Design

Status: approved in Plannotator on 2026-07-27.

## Objective

Restore the missing R4 scene behavior in R5 in three ordered slices:

1. make `smp_base` anisotropic;
2. render `MT_TREE_ST` and `MT_TREE_PM` through their real R4 data and shader
   paths;
3. render `MT_LOD` through R4's SSA-driven child/impostor transition.

The work ends when the Anomaly R5 smoke environment shows distant alpha-tested
geometry, nearby and distant trees, progressive tree mesh selection, and
crossfading LOD impostors without regressing the already validated terrain and
fence rendering.

## Chosen Approach

Add faithful R4 adapters at the existing R5 visual, draw-packet, shader, and
Vulkan seams. Preserve the on-disk data formats and compile the existing
archive-backed R4 shaders through the R5 DXC path.

Rejected alternatives:

- CPU-baking simplified tree meshes loses R4 wind, packed lighting, and
  progressive mesh behavior.
- Inventing replacement shaders violates the shader-source fidelity goal and
  risks another visually plausible but behaviorally wrong implementation.
- Building a general renderer-resource framework first expands the task beyond
  the demonstrated rendering gaps.

## Anisotropic Base Sampling

Query and enable Vulkan's `samplerAnisotropy` device feature when supported.
Configure R5's `smp_base` sampler with R4's default anisotropy of 8, capped by
`VkPhysicalDeviceLimits::maxSamplerAnisotropy`.

If the feature is unavailable, retain linear filtering, disable anisotropy,
and emit one explicit compatibility warning. Log the selected anisotropy during
R5 Vulkan initialization so runtime evidence identifies the active path.

This slice changes only the base material sampler. Other named R4 samplers keep
their existing filtering contracts.

## Tree Visual Data

Replace the current non-rendering tree placeholder with a dedicated R5 tree
visual record.

Load the same chunks as R4:

- `OGF_GCONTAINER` selects the shared level vertex/index buffers and records
  `vBase`, `vCount`, `iBase`, and `iCount`;
- `OGF_TREEDEF2` supplies the tree transform, color/hemi/sun scale, and
  color/hemi/sun bias;
- `OGF_SWICONTAINER` supplies the slide-window table for `MT_TREE_PM`.

Preserve R4's half-scale adjustment for the loaded lighting scale and bias.
Validate every shared-buffer and slide-window range before accepting the
visual. A malformed tree is rejected with its visual identity and failing
range rather than silently replaced by an empty hierarchy.

## Tree Vertex and Shader Contract

Admit the actual tree vertex declaration from `level.geom` as a dedicated R5
vertex contract. Do not expand or bake it into the generic sampled-mesh layout.
The declaration, reflected SPIR-V inputs, buffer stride, and attribute formats
must agree before pipeline creation.

Compile the R4 tree vertex/pixel shader recipe selected by the visual's existing
blender and material metadata. Shader sources and includes continue to come
from `$game_shaders$/r3` through the engine VFS and existing DXC cache. Alpha
reference, texture bindings, culling, depth state, and blending come from that
R4 recipe; no R5-only tree shader is introduced.

The active R5 scene pass must provide the R4 constants needed by those shaders:

- tree transform and view-relative transform;
- quantization constants;
- current and previous wave/wind values;
- color, hemisphere, and sun scale/bias;
- active and previous grass-bender data when the selected R4 shader consumes
  it.

R5 currently has no equivalent tree shadow pipeline, so shadow-map rendering is
not part of this tranche. The scene-pass geometry, animation, progressive LOD,
material, and alpha behavior are required.

## Static and Progressive Tree Drawing

`MT_TREE_ST` draws the complete validated shared-buffer slice.

`MT_TREE_PM` selects a slide-window entry with R4's formula:

```text
lod_id = floor((1 - lod) * (window_count - 1) + 0.5)
```

It then draws `num_verts`, `iBase + offset`, and `num_tris` from that entry.
Selection uses the same per-visual LOD value already calculated by scene
submission. The last selected entry remains valid when a caller supplies a
negative LOD, matching R4.

## MT_LOD Data

Replace the current empty `MT_LOD` hierarchy placeholder with an R5 LOD visual
that owns:

- its hierarchy children;
- all eight `OGF_LODDEF2` facets;
- the four stored vertices per facet, including position, UV, packed RGB/hemi,
  and sun;
- the calculated facet normals;
- R4's sphere-to-facet `lod_factor`.

The loader must retain the hierarchy child relationship as well as the
impostor data. A valid `MT_LOD` is not reduced to either half of that contract.

## SSA Transition

Use the same R4 decision:

- `ssa >= r_ssaLOD_A`: submit children only;
- `r_ssaLOD_B < ssa < r_ssaLOD_A`: submit both children and impostor;
- `r_ssaDISCARD <= ssa <= r_ssaLOD_B`: submit the impostor only;
- `ssa < r_ssaDISCARD`: submit neither.

Multiply calculated SSA by the visual's `lod_factor` before applying the
thresholds. Use the renderer's existing R4-derived console thresholds rather
than adding R5-only distance constants.

For each submitted impostor, select the two facets with the greatest
camera-direction dot products. Generate the four R4 hardware vertices,
including the half-radius camera shift, dual positions/normals/UVs, packed
lighting, facet interpolation, and SSA-derived alpha.

Group compatible impostors by material and pipeline, upload their transient
vertices once per frame, and draw indexed quads. The existing R4 LOD shader
recipe consumes the dual-facet interpolation data; no billboard replacement
shader is permitted.

## Failure and Diagnostics

Remove the existing one-time placeholder warnings after the real paths land.
Replace them with actionable load or pipeline errors.

Runtime diagnostics must report at least:

- selected base-sampler anisotropy;
- loaded static/progressive tree counts;
- malformed tree or slide-window ranges;
- loaded LOD visual count;
- per-frame tree draws, selected progressive windows, child LOD submissions,
  and impostor submissions while R5 diagnostics are enabled.

Normal play must not emit per-object log spam.

## Ordered Delivery

Keep each slice independently reviewable and commit it before starting the
next:

1. anisotropic `smp_base`;
2. tree loading, shader contract, constants, and static/progressive drawing;
3. `MT_LOD` loading, SSA submission, transient impostor generation, and
   crossfade drawing.

Preserve unrelated dirty-worktree changes. Builds, archive work, and bulk
shader compilation remain serialized through `tools/run-heavy --`.

## Validation

Each slice requires focused static or unit coverage for its pure contracts,
followed by the relevant R5 build.

Final validation requires:

1. focused tests for anisotropy selection, tree range validation, progressive
   window selection, LOD factor calculation, SSA path selection, and facet
   interpolation;
2. reflected SPIR-V checks against the admitted tree and LOD vertex contracts;
3. a serialized MinGW R5 build with at most four compiler jobs;
4. an Anomaly smoke launch from `_build/runtime/anomaly-smoke/`;
5. runtime evidence that tree and LOD packets are being submitted;
6. screenshots or direct user confirmation that fences remain transparent at
   distance, trees render and animate, progressive trees change complexity,
   and distant LOD proxies crossfade rather than pop;
7. confirmation that the validated terrain appearance remains unchanged.

Vulkan validation-layer results may be reported only if a layer is actually
available and active in the Wine smoke environment.

## Explicitly Out of Scope

- R5 shadow-map support for trees or LOD impostors.
- Reworking R4 or its shader compilation.
- Replacing the R4 shaders with hand-authored R5 shaders.
- A general-purpose renderer resource abstraction.
- Bindless resources, dynamic rendering migration, or unrelated Vulkan
  modernization.
