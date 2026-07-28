# R5 Source-Faithful Unlit Rendering Design

## Objective

Remove the visible pale and orange foliage corruption and display faithful
unlit R4 base color without authoring an R5 replacement shader. R4
lighting/combine remains a separate task because the current R5 frame does not
produce the full set of resources consumed by `combine_1`.

## Current State

R5 runs existing R4 deferred vertex and fragment shaders for static geometry,
terrain, trees, and LODs. Those shaders write position/material data and
albedo/gloss data to two G-buffer attachments.

R5 then runs a locally authored fullscreen `gbuffer_compose` shader. Its
temporary square-root brightness lift is not part of R4 and visibly changes
the base-texture palette.

Tree recipes have a second mismatch. In R4, the blender's `oBlend` property is
passed to `uber_deffer` as the alpha-reference selector. It selects the
`deffer_base_aref_*` pixel shader, whose `clip` operation provides foliage
coverage, while the deferred G-buffer pass itself remains non-blended. R5
currently enables Vulkan source-alpha blending for those recipes on both
G-buffer attachments. Their output alpha channels contain G-buffer material
values such as gloss, not foliage coverage, so blending corrupts position and
albedo data.

## Design

### Direct R4 albedo presentation

Route fragment output location 1 from the R4 deferred shaders directly to the
sRGB swapchain attachment in subpass 0. Keep the position/material G-buffer and
depth attachment unchanged. Subpass 1 reuses the swapchain color attachment
with load-preserving behavior for forward, HUD, and UI draws.

Remove the intermediate albedo images, views, memory, input-attachment
descriptors, compose descriptor layout and pool allocation, compose pipeline
layout, compose pipeline, embedded compose SPIR-V, and fullscreen compose draw.
`begin_forward_subpass()` only advances to subpass 1 and marks it active.

The swapchain's sRGB format performs the required linear-to-sRGB conversion
for the linear values emitted by the R4 shaders. No R5 color-transform shader
is introduced.

### R4 tree recipe parity

Create the tree pipeline families as follows:

- `TreeWind` uses `deffer_tree_flat` plus `deffer_base_flat`;
- `TreeStatic` uses `deffer_tree_s_flat` plus `deffer_base_flat`;
- `TreeWindBlend` uses `deffer_tree_flat` plus
  `deffer_base_aref_flat`;
- `TreeStaticBlend` uses `deffer_tree_s_flat` plus
  `deffer_base_aref_flat`.

All four pipelines disable Vulkan color blending. The R4 alpha-tested shader
alone controls coverage for the two `*Blend` recipes.

## Alternatives Rejected

### Keep the custom compose shader and output raw albedo

This is a smaller edit, but it preserves an R5-authored shader where the
renderer can present the existing R4 shader output directly.

### Copy or blit the albedo image to the swapchain

This avoids attachment remapping but requires leaving the render pass, image
layout transitions, a transfer operation, and another render pass for UI. It
adds synchronization without improving the unlit result.

### Port R4 `combine_1` in this slice

`combine_1` expects accumulator, material LUT, environment and sky textures,
AO, depth, tonemap, motion-vector, and related inputs that R5 does not yet
provide. Wiring it correctly is a lighting-port milestone, not an easy
extension of this rendering fix.

## Failure Handling

Swapchain creation remains transactional. Any render-pass or pipeline failure
cleans the replacement swapchain payload before returning fatal status. The
direct route must support the selected swapchain format as a color attachment;
that capability is already required for swapchain creation.

If runtime validation shows that consecutive subpasses cannot preserve the
direct swapchain attachment on a supported Vulkan 1.3 device, implementation
stops for redesign. It must not fall back to a new compose shader.

## Validation

- Add a focused contract test for the four R4 tree recipes: selected fragment
  family and disabled G-buffer blending.
- Add or update render-pass contract tests for direct albedo presentation and
  the absence of a compose draw dependency where a suitable seam exists.
- Run the focused R5 Vulkan-core and shader-runtime tests.
- Build `AnomalyR5.exe` through `tools/run-heavy --` with at most four jobs.
- Launch the disposable Anomaly smoke root into `player - quicksave_4`.
- Capture a fresh game-owned screenshot and compare it with the failing R5
  screenshot and existing R4 reference.
- Verify terrain, trees, LODs, HUD, and UI remain visible and the log contains
  no R5 recording or Vulkan validation errors.

## Stop Condition

The fix is complete when R5 has no custom G-buffer compose shader or pipeline,
R4 tree alpha-test recipes do not use Vulkan G-buffer blending, the focused
tests and full R5 build pass, and a fresh game-owned screenshot shows faithful
unlit base colors with transparent foliage and no pale or orange corruption.
