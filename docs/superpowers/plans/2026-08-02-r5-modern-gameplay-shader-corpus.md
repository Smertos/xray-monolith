# R5 Modern Gameplay Shader Corpus: Implementation Plan

Status: approved design translated into autonomous execution phases.

Date: 2026-08-02

Approved design: `18de2648`,
[`2026-08-02-r5-modern-gameplay-shader-corpus-design.md`](../specs/2026-08-02-r5-modern-gameplay-shader-corpus-design.md).

## Objective and final stop condition

Produce an R5-owned, bindless, GPU-driven Vulkan gameplay shader corpus and
integrate it into the graph-only renderer. Preserve the complete R4 renderer
configuration surface and final visible behavior for equivalent settings.

Stop only when every R4 gameplay shader/recipe/setting ledger row is
`parity-proven` or `excluded-with-evidence`, F6/F8 reload is transactional,
Linux and Windows validation is clean, and no legacy gameplay command records.

## Execution rules

- Treat R4 sources, recipes, settings, pass behavior, and captures as the
  reference; do not use current R5 gameplay shaders as parity inputs.
- Keep menu, loading, fonts, and ordinary 2D UI working throughout.
- Keep SSFX outside this program.
- Preserve existing console/config identities and value semantics.
- Use no mesh-shader or ray-tracing dependency.
- Serialize builds, archive extraction, and bulk shader compilation through
  `tools/run-heavy --`; builds use at most four jobs and corpus work at most
  two workers after a one-worker pilot.
- Run only from `_build/runtime/anomaly-smoke/`; never modify or launch from
  `/extra/Games/Anomaly/`.
- Work breadth-first and commit every independently proven slice.
- Failed reload or graph candidates retain the last valid generation.

## Phase 0: synchronous manual hot reload

### Slice 0A: renderer reload seams

- Add explicit shader-only and complete-graph reload entry points to the R5
  renderer interface.
- Reuse the active graph root and VFS readers.
- Shader-only reload rereads and recompiles active program sources while
  requiring the current contracts/layouts/resources to remain compatible.
- Graph reload reruns complete transactional graph staging.
- Publish replacements at a safe frame boundary and retain old Vulkan objects
  until both frames-in-flight retire.
- Execute synchronously; no worker, watcher, queue, or busy state.

Evidence: focused runtime/graph tests prove success, retained state on every
candidate failure, correct dependency invalidation, and distinct reload scope.

Commit: `feat(r5): add transactional manual reload seams`

### Slice 0B: commands, keys, and diagnostics

- Register `r5_reload_shaders` and `r5_reload_render_graph` only for a live R5
  renderer.
- Add fresh-config F6/F8 bindings through the existing console-binding system
  without overwriting user customizations.
- Log request, start, source/family counts, publication generation, elapsed
  time, and retained generation with precise diagnostics on failure.

Evidence: focused console/input contracts plus runtime log markers for both
keys and a deliberately invalid loose shader.

Commit: `feat(r5): bind and report manual reload commands`

### Slice 0C: runtime smoke

- Load the direct-save smoke once.
- Exercise F6 and F8 in the loaded game.
- Override an existing R5 shader from loose smoke gamedata, observe the valid
  visual reload, introduce an invalid edit, observe rejection/retention, then
  restore and reload.
- Remove disposable loose smoke content after the test.

Evidence: screenshots, request/publication/rejection logs, validation-clean
shutdown, and an unchanged canonical Anomaly tree.

## Phase 1: immutable R4 snapshot and completeness ledger

### Slice 1A: source snapshot

- Refresh `_build/r5-shader-migration/r4-reference/` from canonical archives
  with original names/content and an extraction manifest.
- Hash archive inputs, extracted outputs, and tracked R4 overlays.
- Record layered provenance without normalizing hazards away.

Commit only production documentation/tool changes; `_build` output remains
ignored evidence.

### Slice 1B: semantic inventory

- Inventory stages, includes, `.s` recipe functions/call sites, ordered macros,
  fixed state, resources, outputs, and console-setting consumers.
- Reconcile runtime-created/cache identities separately from source files.
- Group exact duplicates and wrapper roots without treating groups as final
  pipeline compatibility.

### Slice 1C: tracked ledger

- Publish the non-runtime R4-to-R5 mapping ledger.
- Classify every row as mapped or excluded-with-evidence before authoring.
- Name target family, differentiating behavior, setting dependencies,
  structural variants, and parity scenes.

Commit: `docs(r5): map the complete R4 gameplay shader corpus`

## Phase 2: shared ABI and compiler matrix

- Author versioned shared HLSL ABI headers under `gamedata/shaders/r5/common`.
- Define frame/settings data, bindless texture/sampler arrays, materials,
  geometry, instances, draws, skins, lights, graph-local resources, and small
  push constants.
- Author vertex/index pulling and transform/surface/G-buffer helpers.
- Extend JSON contracts, reflection, Vulkan layouts, and pipeline construction
  only as demanded by representative shaders.
- Compile and reflect representative rigid, skinned, compute, lighting, and
  fullscreen entry points before broad family authoring.
- Verify F6 dependent-include reload.

Commit coherent ABI slices separately as their representative paths pass.

## Phase 3: GPU work generation

- Add graph-visible scene, material, geometry, instance, and settings builtins.
- Add mega-buffer/resource upload and stable retirement.
- Author depth-pyramid, culling, occlusion, LOD, classification, compaction,
  indirect-command, and light-list compute shaders.
- Validate generated command bounds and family bins without enabling final
  gameplay presentation.

## Phase 4: complete surface corpus

- Author depth and shadow variants.
- Author rigid, skinned, vegetation, terrain, LOD, HUD-world, and deferred
  particle families.
- Implement material flags for compatible R4 surface features and explicit
  variants for masked/steep/tessellated/incompatible output behavior.
- Close compile, ABI, setting, and reload gates for the entire surface layer.

## Phase 5: lighting, atmosphere, and forward corpus

- Author sun, punctual, shadow, emissive, ambient/hemi, AO, and volumetric
  families.
- Author sky, clouds, fog, water, transparency, particles, wallmarks, weather,
  portals, gameplay surfaces, and distortion families.
- Preserve every associated R4 setting and algorithm token.

## Phase 6: post and fluid corpus

- Author composition, luminance/exposure, bloom, tone/color mapping, AA/MSAA/
  SMAA, shafts, DOF/bokeh, gameplay overlays, distortion resolve, and final
  scene output.
- Author distinct fluid simulation/raymarch entry points with shared helpers.
- Close all remaining shader-only ledger rows before presentation integration.

## Phase 7: graph integration and parity

Integrate and validate complete visible layers in this order:

1. visibility and depth;
2. G-buffer geometry;
3. sun and local lighting;
4. shadows and AO;
5. sky, atmosphere, and volumetrics;
6. forward transparency, water, particles, weather, wallmarks, and effects;
7. composition and post;
8. first-person HUD-world and gameplay overlays; and
9. fluid effects and final mapped families.

Each layer must pass deterministic targeted R4 captures before later layers
can conceal its errors.

## Phase 8: closure campaign

- Run every preset, token option, enable flag, structural variant, and declared
  setting interaction.
- Run extended save/load, level transition, weather, resolution, setting, and
  repeated reload playtests.
- Run native and MinGW builds/tests and validation-clean Vulkan smoke.
- Review standards and approved-spec compliance in the primary session because
  repository policy forbids unrequested subagents.
- Close the ledger and remove every dormant legacy gameplay recording path.

Final commit sequence remains evidence-driven; no phase is declared complete
from compilation or cache hits alone.
