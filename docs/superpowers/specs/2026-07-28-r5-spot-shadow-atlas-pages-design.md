# R5 Multi-Page Spot-Shadow Atlas Design

## Objective

Extend the proven R5 single-spot shadow path to every visible shadowed spot
light that has a supported caster, while continuing to compile and execute the
existing R4 HLSL shader corpus unchanged. Preserve the current deferred render
pass and FP16 light accumulator.

This is one incremental slice of full R4 lighting parity. Point-light cube
faces, alpha-tested/tree/detail caster coverage, sun cascades, translucent
shadows, volumetrics, and MSAA remain separate slices.

## R4 Behavior to Preserve

R4 computes an adaptive square shadow-map size for each visible shadowed light,
sorts lights by descending size, and first-fit packs them into 2048 by 2048
atlas pages. Its tile size depends on screen-space area, intensity, range, cone,
`r2_ls_squality`, and `ssfx_shadows`; it retains the previous size when the
change is below the one-percent hysteresis threshold.

R4 renders all lights assigned to an atlas page before accumulating those
lights. The spot accumulation shader receives an atlas-adjusted `m_shadow`
matrix using a one-texel inset and samples the existing `Texture2D s_smap`.

## Vulkan Scheduling Constraint

R5 begins its deferred render pass while recording the frame and cannot pause
that traditional render pass to overwrite one shadow image between local-light
draws. Reusing one atlas page exactly as R4 does would therefore require an
unrelated lighting-topology rewrite.

R5 will instead retain one depth image per simultaneously needed R4 atlas page.
All page images are rendered in one shadow command buffer before the already
recorded main frame is submitted. Local-light draws then sample their assigned
page during the existing lighting subpass. This preserves the shader contract,
tile packing, and visible result without disturbing the validated deferred
surface path.

## Components

### Adaptive tile scheduler

The renderer-facing light snapshot gains a stable, non-pointer identity. R5
uses it to retain the previous adaptive tile size and reproduce R4's one-percent
hysteresis across frames.

For every visible, non-HUD, shadowed spot light with at least one currently
supported overlapping caster, the scheduler:

1. Computes the R4 adaptive tile size from the current console settings and
   light/camera state.
2. Sorts candidates by descending tile size.
3. Runs R4's critical-point, first-fit square allocator.
4. Opens additional logical pages until every candidate is assigned; there is
   no fixed page cap and no overflow light is silently downgraded.
5. Records page index, tile origin, tile size, light transform, and flat caster
   ranges in a backend-neutral frame packet.

The current camera-queue caster source remains temporarily limited to opaque
static LMH geometry and CPU-skinned deferred models. The scheduler makes this
limitation explicit and does not claim full caster parity; the later shadow
collector slice replaces that source with R4-equivalent light-subspace
traversal and adds alpha-tested, tree, detail, and other caster classes.

### Persistent atlas-page pool

`VulkanCore` owns a grow-only pool of 2048 by 2048 D32 sampled depth images.
Before recording a shadow batch it ensures the pool contains the requested page
count. Pages are reused across frames and destroyed at renderer shutdown.
Allocation failure fails the frame visibly rather than rendering a light with
the wrong page.

Each page has one sampled image view. Shadowed-spot descriptor sets are indexed
by atlas page and swapchain image because their G-buffer bindings are
swapchain-specific. Swapchain recreation rebuilds this descriptor matrix for
all existing pages; growing the pool allocates the new page's descriptors
against the current swapchain.

### Batched shadow producer

One `SpotShadowPass` contains flat model/static caster arrays plus one draw
record per light. A draw record identifies its atlas page, tile rectangle, and
caster subranges.

One per-frame command buffer loops over pages. For each page it transitions the
image to depth-attachment layout, clears it once, begins Vulkan 1.3 dynamic
rendering, and records every assigned light using tile viewport/scissor state.
It then transitions the page to shader-read layout. Queue order keeps all page
production ahead of the main deferred command buffer without CPU/GPU waits
between lights.

The producer continues to use exact R4 `shadow_direct_model`/`dumb` and
`shadow_direct_base`/`dumb` programs. Static shadow input remains the verified
single `float3 POSITION` ABI at byte offset zero.

### Atlas-aware spot consumer

`SpotLightDraw` carries its page index rather than a boolean shadow flag. Its
`m_shadow` construction follows R4 `accum_spot` exactly:

- `(tile_size - 2) / 2048` usable dimension;
- `(tile_x + 1) / 2048` and `(tile_y + 1) / 2048` origin;
- half-texel offset;
- existing R4 depth scale and bias.

The original `accum_spot_normal_nomsaa` shader samples the selected page through
its unchanged `s_smap` binding. Spots without supported shadow scheduling keep
the current unshadowed shader path until their missing caster/light class is
implemented; they never sample another light's atlas data.

## Resource and Failure Semantics

- Atlas pages and descriptors grow transactionally: partially created Vulkan
  objects are destroyed if any step fails.
- Page images are never rewritten while an earlier frame can still sample
  them. The existing frame fence is waited before page reuse; the shadow batch
  and main frame remain ordered on the same graphics queue.
- Descriptor indexing and caster ranges are validated before command recording.
- Device loss, allocation failure, invalid packet ranges, or shader creation
  failure takes the existing fatal diagnostic path.
- The single-light occlusion query was implementation proof, not production
  scheduling state. Temporary per-page query instrumentation may be used for
  runtime validation and is removed once the batch is proven.

## Validation

The slice is complete only when all of the following hold:

1. Focused native shader-runtime, SPIR-V metadata, Vulkan-core, frame-recipe,
   surface-contract, and light-world tests pass.
2. The MinGW `AnomalyR5.exe` target builds with at most four compiler jobs.
3. A detached real-save smoke reaches the world with more than one shadowed spot
   scheduled when the scene provides them, and runtime instrumentation proves
   nonzero depth samples on every populated atlas page.
4. The log contains no R5 fatal, Vulkan error, shader-recording failure, or
   wrong-page fallback.
5. A captured frame remains visually stable relative to the proven deferred
   surface baseline.
6. The test game is closed after evidence collection and `git diff --check`
   passes before commit.

## Stop Condition

Stop this slice after every supported visible shadowed spot is assigned to a
dynamically provisioned R4-style atlas page, produces its own depth data, and
samples the correct page/tile through the existing R4 spot shader. Keep the
overall full-lighting goal active for the explicitly separate remaining light,
caster, sun, volumetric, and MSAA work.
