# R5 visible render-graph execution

## Objective

Execute the production bootstrap render graph after the legacy world render pass
and make its final output visible in the acquired game-window swapchain image.

## Expected outcome

- A staged render-graph generation owns dynamic-rendering-compatible graphics
  pipelines created from the graph's compiled SPIR-V and node pipeline layouts.
- Per-frame execution resolves transient graph resources from the frame-in-flight
  index and the external present resource from the acquired swapchain image.
- Compiled synchronization barriers and graphics nodes record in graph order.
- Each bootstrap graphics node binds its three-set ABI, draws one fullscreen
  triangle, and leaves the graph's declared final image in present layout.
- The existing legacy scene pass remains active during this tracer slice. The
  graph replaces only adaptive-luminance/post-combine presentation when a valid
  graph generation is active, so startup can retain the old fallback path.
- Shader or graph reload remains transactional: a failed pipeline generation
  does not replace the active generation.

## Public seams and validation

- `R5RenderGraphVulkanLayoutOwner::stage` proves transactional Vulkan pipeline
  creation and retirement through its existing fake call table tests.
- A pure frame execution resolver proves node order, attachment/image selection,
  descriptor selection, and barrier lowering without a live Vulkan device.
- Native and MinGW builds/contracts prove both host configurations.
- The disposable Anomaly smoke root provides the acceptance test: direct-load a
  save, observe the render-graph execution log marker, and capture the game
  window or screenshot showing the graph output.

## Stop condition

Stop after the production bootstrap graph visibly renders in the disposable
Anomaly game window and all temporary diagnostics are removed. Do not add scene
bucket ingestion, GPU culling, indirect draws, compute nodes, depth attachments,
or general pipeline-state permutations in this slice.
