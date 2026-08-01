# R5 Vulkan graph lifecycle slice 4e

## Objective

Connect the render-graph Vulkan layout owner to the production `VulkanCore`
device and two-frames-in-flight lifecycle without changing legacy R5 drawing.

## Expected outcome

- `VulkanCore` creates one layout owner from the selected Vulkan device and its
  descriptor-indexing limits.
- Callers can stage a validated layout plan and publish it only between frames.
- Successful frame-fence waits retire graph generations and bindless slots.
- Successful graphics submissions register the generation used by that frame.
- Shutdown destroys graph-owned Vulkan objects before destroying the device.

## Final artifact

A public staging/publishing seam in `R5VulkanCore`, production lifecycle wiring,
and focused source/test coverage for that seam.

## Stop condition

Stop after native and MinGW validation proves the lifecycle wiring. Do not load
graph JSON, record graph nodes, create graph pipelines, or replace the existing
R4-compatible render path in this slice.
