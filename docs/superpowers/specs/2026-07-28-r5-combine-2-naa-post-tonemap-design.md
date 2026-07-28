# R5 `combine_2_NAA` Post-Tonemap Design

## Objective

Restore R4's non-AA post-combine output stage in R5 by compiling and executing
the existing `stub_notransform_aa_AA` / `combine_2_NAA` HLSL pair through the
Vulkan runtime shader path. The pass must transform R5's composed scene into
the final SDR swapchain image without reimplementing the shader's tone-mapping
math.

## Scope

This slice ports only the non-AA, non-distortion `combine_2_NAA` path.
Unavailable post-processing inputs, including bloom, are represented by
semantically neutral resources. AA, distortion, bloom generation, motion blur,
and complex post-processing remain separate parity slices.

The existing `bloom_luminance_3` history remains intact, but this design does
not claim that `combine_2_NAA` consumes it. The current R4 shader applies its
fixed Uncharted tone-mapping controls and does not declare `s_tonemap`.

## Considered Approaches

1. Render the composed scene into an offscreen image and execute
   `combine_2_NAA` into the swapchain. This preserves R4's two-stage topology
   and is the selected approach.
2. Copy the existing swapchain image into a temporary image and run the post
   pass back into the swapchain. This minimizes render-pass changes but
   quantizes the intermediate scene and adds an avoidable transfer.
3. Implement equivalent tone mapping in a new Vulkan shader. This is smaller
   mechanically but violates R5's requirement to reuse the existing R4 shader
   corpus.

## Architecture and Data Flow

The current deferred render pass will write its final color into a per-swapchain
offscreen composed-scene image instead of the swapchain. The image will support
color-attachment and sampled-image usage and use a format accepted by the
runtime-compiled R4 shader.

After the deferred render pass:

1. Transition the composed-scene image for fragment sampling.
2. Begin Vulkan 1.3 dynamic rendering against the acquired swapchain image.
3. Bind the reflected `combine_2_NAA` descriptor ABI:
   - `s_image`: composed scene;
   - `s_position`: the existing position G-buffer;
   - `s_bloom`: a black neutral texture;
   - remaining reflected resources: existing or neutral resources according
     to their shader semantics;
   - R4 static and post-tonemap constant buffers at their reflected bindings.
4. Draw the R4 full-screen `v_aa` quad with the Vulkan half-pixel correction
   already proven by the luminance work.
5. Transition the swapchain image for screenshot readback or presentation.
6. Run luminance reduction from the composed-scene image, not from the
   post-tonemapped swapchain image.

Resource creation remains transactional with swapchain creation. Unsupported
intermediate formats or missing shader compilation fail with an explicit R5
diagnostic rather than silently selecting invented shader behavior.

## Constants

R5 will supply the exact reflected `$Globals` layout required by
`combine_2_NAA`. Existing R4 console values for `tnmp_a` through `tnmp_w`,
`tnmp_exposure`, `tnmp_gamma`, and `tnmp_onoff` are reused or registered with
their R4 defaults. Motion-blur constants are neutral for this slice.

## Validation

- Build the MinGW R5 preset through `tools/run-heavy`.
- Run the focused Linux Vulkan-core and shader-runtime tests.
- Launch only the disposable Anomaly smoke root.
- Capture a frame with headless RenderDoc.
- Prove that:
  - the deferred pass writes the offscreen composed-scene image;
  - `combine_2_NAA` reads that image and writes the swapchain;
  - its reflected tone-mapping constants contain the R4 runtime values;
  - the luminance chain reads the pre-tonemap composed scene;
  - no Vulkan validation or runtime fatal is introduced.

## Stop Condition

Stop and commit when the authentic `combine_2_NAA` pass produces the final SDR
image and the RenderDoc evidence proves the intended resource flow. Do not fold
AA, distortion, bloom generation, or a replacement adaptive-exposure formula
into this slice.
