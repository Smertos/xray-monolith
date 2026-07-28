# R5 Full R4 Lighting: Implementation Plan

Status: approved design translated into dependency-ordered implementation
slices.

Date: 2026-07-28

Approved design: `a3835f660`,
[`2026-07-28-r5-full-r4-lighting-design.md`](../specs/2026-07-28-r5-full-r4-lighting-design.md).

## Objective and stop condition

Reimplement the complete lighting behavior reachable in R4 for the canonical
Anomaly snapshot, using the existing R4 HLSL shader corpus compiled to SPIR-V
and executed through Vulkan 1.3.

The work is one parity milestone with internal evidence gates. It stops only
when every lighting-ledger row is `parity-proven` or
`excluded-with-evidence`, the real Anomaly save remains playable, and the
Vulkan validation log is clean.

This plan does not authorize replacement lighting shaders, a D3D11 state
emulator, HDR10 presentation, or unrelated post-processing.

## Current-state constraints

- `R5ShaderRuntime` loads R3 shader sources through the game VFS and compiles
  vertex or fragment stages with DXC for Vulkan 1.3. It does not yet model
  complete program permutations or expose SPIR-V resource layout.
- `R5VulkanCore` owns fixed descriptor layouts, fixed surface pipelines, a
  position attachment, depth, and direct albedo output to the swapchain.
- `R5RenderInterface::Calculate` collects visible geometry but not
  `STYPE_LIGHTSOURCE` objects. `Render` records surface work followed directly
  by forward/UI work.
- `R5Light` retains setter values but has no spatial or frame participation.
  `R5ObjectSpecific` returns constants. R5 environment adapters do not provide
  a complete immutable frame environment.
- R4 renders surface data, sun cascades, local-light shadows, FP16
  accumulation, emissive work, local lights, `combine_1`, forward work,
  volumetrics, luminance adaptation, and final SDR composition in a defined
  order.
- The canonical game keeps most shader sources in archives. Runtime shader
  discovery and compilation must continue through VFS; loose-file presence is
  not the denominator.

## Commit and validation discipline

Each numbered slice ends in one reviewable commit after its tests and stated
runtime discriminator pass. A later slice may extend a module introduced
earlier, but it may not bypass a failed evidence gate.

All builds and bulk shader compilation use `tools/run-heavy --`, with builds
capped at four jobs and shader-corpus work starting at one worker. Before each
build, any earlier smoke game is closed. Runtime work uses only
`_build/runtime/anomaly-smoke/`.

No slice claims visual parity from compilation alone. No slice claims full
lighting from one screenshot.

## Slice 1: shader program identities and lighting census

### Production changes

- Extend `R5ShaderStage` and `R5ShaderProgramProvider` to represent every
  graphics stage required by reachable R4 lighting and shadow programs.
- Introduce a typed `R5ShaderProgramKey` containing stage source identity,
  entry point, target profile, ordered defines, and R4 recipe identity.
- Extend `R5ShaderRuntime` and `R5ShaderCache` so permutation identity and
  include closure participate in cache keys and diagnostics.
- Add a lighting-specific corpus description under
  `src/Layers/xrRenderPC_R5/` that lists the R4-created lighting, shadow,
  luminance, volumetric, and required combine programs. The list is derived
  from R4 blender and render-target creation sites, not from loose files.
- Add a runtime census mode that resolves sources through VFS and compiles the
  listed programs without creating Vulkan pipelines.

### Expected files

- Modify `R5ShaderProgramProvider.h`, `R5ShaderRuntime.{h,cpp}`,
  `R5ShaderCache.{h,cpp}`, and their CMake source lists.
- Add `R5LightingShaderCorpus.{h,cpp}`.
- Extend `tests/r5_shader_runtime/**`.

### Tests and evidence

- Unit-test stage/profile mapping, define ordering, cache invalidation,
  duplicate identities, missing archived sources, and diagnostic provenance.
- Run the census against the disposable Anomaly root through the serialized
  heavy lane.
- Record one result for every listed program: compiled or rejected with exact
  source/define/include diagnostics.

### Commit

`feat(r5): inventory and compile R4 lighting programs`

## Slice 2: SPIR-V resource contracts

### Production changes

- Add a narrow SPIR-V metadata reader for the decorations and type
  instructions R5 needs: stage inputs/outputs, descriptor set, binding,
  descriptor kind, array count, block size, member offsets, and push-constant
  ranges.
- Preserve HLSL resource names when emitted by DXC and map R4 semantic names to
  reflected bindings. Reflection describes layout; it does not decide R5
  compatibility.
- Add `R5ProgramLayout` validation that rejects conflicting bindings, missing
  required resources, unsupported descriptor types, and constant-layout
  disagreement before pipeline creation.
- Keep explicit sampler policy and attachment meaning in typed R5 recipes,
  rather than inferring renderer behavior from names alone.

### Expected files

- Add `R5SpirvMetadata.{h,cpp}` and `R5ProgramLayout.{h,cpp}`.
- Extend `R5ShaderProgramProvider.h` and `R5ShaderRuntime.cpp`.
- Add focused native tests and static SPIR-V fixtures.

### Tests and evidence

- Cover malformed modules, duplicate decorations, arrays, sampled images,
  samplers, uniform/storage blocks, push constants, and exact member offsets.
- Reflect every program accepted by the Slice 1 census and persist a
  machine-readable diagnostic summary under `_build/`.

### Commit

`feat(r5): validate reflected shader resource contracts`

## Slice 3: Vulkan frame recipe and image lifetime

### Production changes

- Extract extent-dependent image ownership, stage declarations, and barriers
  from the monolithic swapchain path into `R5FrameResources` and
  `R5FrameRecipe`.
- Represent named semantic resources: depth/coverage, position/normal/material,
  albedo/gloss, FP16 accumulator, volumetric contribution, scene color,
  luminance levels/history, and final SDR output.
- Use Vulkan 1.3 dynamic rendering for stages that do not benefit from
  subpasses. Use synchronization2-style stage/access/layout declarations.
- Retain binary acquire/present synchronization at WSI. Do not require
  dynamic-rendering local reads.
- Make creation transactional and rebuild only extent/format-dependent
  resources on swapchain recreation.

### Expected files

- Add `R5FrameResources.{h,cpp}` and `R5FrameRecipe.{h,cpp}`.
- Modify `R5VulkanCore.{h,cpp}`, `R5RenderDeviceRender.{h,cpp}`, and CMake
  contracts.
- Extend `tests/r5_vulkan_core/**`.

### Tests and evidence

- Unit-test valid ordering and rejection of undeclared reads, write/write
  hazards, invalid layouts, missing producers, and history misuse.
- Build and run the existing unlit save before enabling lighting; the extracted
  graph must preserve the current image exactly within screenshot tolerance.

### Commit

`refactor(r5): express frame resources as a Vulkan recipe`

## Slice 4: complete R4 surface contract

### Production changes

- Restore dedicated G-buffer attachments rather than writing albedo directly
  to the swapchain.
- Derive attachment formats and channel semantics from the existing R4 HLSL
  encode/decode contract.
- Route static, LMH, alpha-tested, terrain, tree, LOD, skeletal, and currently
  reachable dynamic geometry through matching R4 deferred producers.
- Restore coverage/stencil meaning, alpha-test behavior, depth convention,
  material identity, normals, albedo/gloss, hemi, and any lighting-required
  channel.
- Keep the removed invented compose shaders deleted.

### Expected files

- Modify `R5DrawPacket.h`, `R5RenderInterface.{h,cpp}`,
  `R5RenderDeviceRender.{h,cpp}`, `R5VulkanCore.{h,cpp}`, and frame-resource
  modules.
- Extend shader corpus/program recipes and R5 Vulkan tests.

### Tests and evidence

- Add isolated G-buffer channel probes with known geometry, normals, textures,
  gloss, hemi, and alpha-test coverage.
- Capture equivalent R4/R5 intermediate resources and compare channel
  semantics before adding light evaluation.

### Commit

`feat(r5): produce the complete R4 lighting surface`

## Slice 5: frame environment and light world

### Production changes

- Move R5 light, glow, and ROS adapters out of the anonymous
  `R5RenderInterface.cpp` implementation into owned modules.
- Make active lights participate in the spatial database and renderer lifetime
  with explicit registration, activation, sector, and destruction semantics.
- Parse level static lights using the same level chunks and values consumed by
  R4.
- During `Calculate`, collect visible `STYPE_LIGHTSOURCE` objects and build an
  immutable `R5FrameLightSet` containing point, spot, shadowed, reflected,
  volumetric, HUD, and player-light facts.
- Build one immutable `R5FrameEnvironment` from the current environment mixer:
  sun direction/color, ambient, hemi, fog, sky/environment maps, wind, and
  required combine constants.

### Expected files

- Add `R5LightWorld.{h,cpp}`, `R5FrameEnvironment.{h,cpp}`, and
  `R5ObjectSpecific.{h,cpp}`.
- Modify `R5RenderInterface.{h,cpp}`, `R5EnvironmentAdapters.cpp`,
  `R5RenderFactory.cpp`, and CMake contracts.
- Add focused native tests for activation, spatial collection, lifetime,
  level-light parsing, environment mixing, and HUD transforms.

### Tests and evidence

- Compare R4/R5 captured frame-light sets for fixed indoor/outdoor scenes.
- Verify muzzle flashes and scripted dynamic lights enter and leave the set at
  the same frames.
- Verify world unload destroys world lights without invalidating game-owned
  light adapters.

### Commit

`feat(r5): collect R4-equivalent frame lights and environment`

## Slice 6: FP16 unshadowed accumulation and emissive work

### Production changes

- Create Vulkan pipelines from existing R4 sun, point, spot, reflected,
  emissive, mask, and required volume shaders.
- Bind reflected shader resources through `R5ProgramLayout`.
- Clear and accumulate into the FP16 light target using R4 blend, depth,
  stencil, cull, and dynamic-state semantics.
- Implement R4 attenuation, volume transforms, HUD-light transforms, indirect
  light generation, and emissive ordering.
- Add a neutral shadow input only for this internal discriminator. It is
  removed when Slice 7 lands and cannot be used for final acceptance.

### Expected files

- Add `R5LightingRenderer.{h,cpp}` and typed lighting draw/constants in
  `R5DrawPacket.h`.
- Modify `R5VulkanCore.{h,cpp}`, `R5RenderDeviceRender.{h,cpp}`,
  `R5RenderInterface.cpp`, and program recipes.

### Tests and evidence

- Use deterministic one-light probes for sun, point, spot, reflected, emissive,
  ambient, and hemi contributions.
- Compare R4/R5 FP16 accumulator captures numerically with documented
  tolerances.
- Run the real save and confirm light movement changes the accumulator without
  Vulkan validation errors.

### Commit

`feat(r5): accumulate R4 lighting in FP16`

## Slice 7: local shadows and sun cascades

### Production changes

- Add backend-private shadow allocation with explicit overflow policy matching
  R4's observable prioritization.
- Generate spot and point/omnipart shadow views and transforms.
- Implement R4 sun cascade selection, matrices, bias, filtering, jitter,
  min/max behavior, and near/far ordering.
- Submit static, skeletal, terrain, tree, detail, alpha-tested, translucent,
  and sorted casters as required by reachable R4 paths.
- Implement reachable single-sample and MSAA lighting/shadow variants from the
  existing R4 shader corpus.

### Expected files

- Add `R5ShadowRenderer.{h,cpp}` and `R5ShadowAtlas.{h,cpp}`.
- Extend frame recipes, visual submissions, light-world data, program recipes,
  and Vulkan-core recording.

### Tests and evidence

- Unit-test atlas packing, stable prioritization, overflow, cube-face/omnipart
  transforms, cascade splits, bias, and caster classification.
- Compare fixed R4/R5 shadow-map and lit-output captures for foliage, moving
  actors, indoor spots, point lights, cascade transitions, translucent
  casters, and relevant MSAA settings.

### Commit

`feat(r5): render R4 local and sun shadows`

## Slice 8: R4 combine, luminance, exposure, fog, and SDR

### Production changes

- Compile and execute existing R4 `combine_1` and luminance programs.
- Bind G-buffer, FP16 accumulator, material lookup, environment maps,
  luminance history, depth, and neutral inputs for explicitly excluded
  post-effects.
- Restore luminance downsampling, one-pixel exposure history, adaptation/reset
  behavior, environment contribution, fog, and tonemapping.
- Write the lit scene to an intermediate scene-color image, then produce the
  final SDR swapchain image exactly once.
- Preserve forward/HUD/UI ordering relative to combine.

### Expected files

- Add `R5CombineRenderer.{h,cpp}` and `R5Exposure.{h,cpp}`.
- Modify frame recipes, environment state, `R5VulkanCore`, and renderer
  recording order.

### Tests and evidence

- Test exposure initialization, ping-pong history, resize/world-load reset,
  adaptation timing, neutral optional resources, and SDR conversion.
- Compare R4/R5 frame sequences across dark-to-bright and bright-to-dark
  transitions, not only individual screenshots.
- Re-run terrain, foliage transparency, HUD, and UI smoke cases to prevent
  regression.

### Commit

`feat(r5): combine R4 lighting into SDR output`

## Slice 9: volumetric lighting

### Production changes

- Compile and execute the reachable R4 volumetric light programs.
- Restore volumetric eligibility, quality, intensity, distance, shadow input,
  reduced-resolution targets, accumulation, blur/combine, and ordering.
- Preserve the existing R4 light flags and environment inputs.

### Expected files

- Add `R5VolumetricRenderer.{h,cpp}`.
- Extend light-world facts, frame resources/recipe, program recipes, and
  combine.

### Tests and evidence

- Compare isolated spot volumetrics, shadowed shafts, resolution/quality
  settings, disabled behavior, and camera motion sequences against R4.

### Commit

`feat(r5): restore R4 volumetric lighting`

## Slice 10: render-object-specific lighting

### Production changes

- Implement R4-equivalent ROS scheduling and smoothing.
- Query environment, spatial lights, geometry/object bounds, hemi directions,
  and sun visibility.
- Produce luminance, hemi, hemi cube, sun, hotness, and glowing results used by
  game and rendering code.
- Preserve force-mode and per-frame update semantics.

### Expected files

- Complete `R5ObjectSpecific.{h,cpp}` and integrate it with
  `R5RenderInterface::Calculate`, light world, and environment state.
- Add deterministic ROS tests.

### Tests and evidence

- Compare fixed object probes under indoor/outdoor, sun occlusion, dynamic
  lights, emissive/hot objects, and smoothing transitions.
- Exercise game consumers that branch on ROS results.

### Commit

`feat(r5): restore R4 object-specific lighting`

## Slice 11: lighting parity closure

### Production changes

- Remove all temporary neutral inputs and transitional unshadowed paths.
- Resolve every lighting-ledger row to `parity-proven` or
  `excluded-with-evidence`.
- Add semantic diagnostics for stages, programs, resources, lights, shadows,
  exposure, ROS, memory, and GPU timings.
- Bound caches, shadow resources, histories, and transient frame allocations.

### Validation

- Run native shader/runtime/frame-recipe tests and source contracts.
- Build `AnomalyR5.exe` through the MinGW heavy lane.
- Run Vulkan validation on canonical indoor, outdoor, day, night,
  moving-light, mixed-shadow, volumetric, MSAA, overflow, resize, world reload,
  and shutdown scenarios.
- Capture matching R4/R5 intermediates and final frame sequences.
- Verify the real detached Anomaly save remains playable and compare CPU/GPU
  timing and memory against the recorded acceptance envelope.

### Commit

`feat(r5): close full R4 lighting parity`

## Required validation commands

Exact configured test names are confirmed with `ctest -N` before filtering.
Representative commands are:

```sh
tools/run-heavy -- cmake --build _build/cmake/linux-r5-vulkan \
  --target xray_r5_vulkan_core_tests xray_r5_shader_runtime_tests -j4

ctest --test-dir _build/cmake/linux-r5-vulkan --output-on-failure \
  -R 'xray\.(r5_shader_runtime|r5_vulkan_core|native_r5_source_contract)'

tools/run-heavy -- cmake --build _build/cmake/mingw-r5-vulkan \
  --target AnomalyR5.exe -j4
```

The newly linked executable is staged only to
`_build/runtime/anomaly-smoke/bin/AnomalyR5.exe`. Runtime launches use
`.scratch/run-renderer.sh r5 save`; each run records the game log, validation
log, game-owned screenshot, and any requested named intermediate captures.

## First implementation action

Begin Slice 1 with failing focused tests for typed program identity and cache
separation. Do not start frame-graph or Vulkan attachment work until the
lighting shader census can name every program and report exact compile
failures from the real VFS corpus.
