# R5 dynamic-rendering plans slice 4i

## Objective

Lower each live graphics node into a self-contained dynamic-rendering and
graphics-pipeline plan, then resolve frame-dependent values into the staged
Vulkan generation without creating Vulkan shader or pipeline objects.

## Expected outcome

- Each live graphics node owns validated vertex and fragment stage binaries,
  source identities, and entry points.
- Color attachments are ordered by location and retain symbolic resource
  identity, semantic format, load/store operations, sample count, and image
  layout.
- Pipeline compatibility state is explicit: topology, cull mode, front face,
  depth-test enable/compare/write, blend enable, and attachment formats.
- Slice 4i supports the current bootstrap contract: triangle-list topology,
  no culling, disabled depth, no depth attachment, single-sample color, and
  replace/no blending. Unsupported or incomplete state rejects the complete
  graph candidate instead of silently choosing Vulkan defaults.
- The backend resolves full-frame render areas, transient FP16 formats, and
  the current swapchain format. Resize or swapchain-format changes restage
  those values from the immutable CPU plan.
- The rendering plan publishes and retires with the same generation as shader
  layouts, descriptors, images, and synchronization.

## Final artifact

A pure graphics rendering-plan compiler, a Vulkan resolution step, generation
plumbing, and focused tests using production bootstrap assets and synthetic
rejection cases.

## Stop condition

Stop after native and MinGW builds and contracts pass. Do not create shader
modules or graphics pipelines, resolve attachment image views, call
`vkCmdBeginRendering`, record barriers, bind pipelines, or issue draws.
