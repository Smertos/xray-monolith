# R5 graph image resources slice 4g

## Objective

Lower live graph image outputs into a Vulkan resource plan, allocate owned
per-frame images as part of a staged graph generation, and write their sampled
or storage descriptors before publication.

## Expected outcome

- The CPU candidate records deterministic image identity, format, extent,
  lifetime, usage, and descriptor consumers.
- Slice 4g supports transient full-frame `image2d<scene_color>` resources and
  external `image2d<present_color>` outputs. Unsupported image semantics,
  history/persistent lifetimes, or incompatible bindings reject the candidate.
- Each owned transient image has one Vulkan image, device-local allocation, and
  view per frame in flight.
- Image handles, descriptor sets, and pipeline layouts belong to the same graph
  generation and retire together after frame fences.
- Any image/allocation/view/descriptor failure destroys only the incomplete
  candidate and preserves the previous pending and active generations.
- Swapchain recreation restages the active CPU graph at the new extent before
  graph execution can later consume it.
- The production bootstrap graph uses a transient FP16 scene image consumed by
  a separate final compose node, but neither node is recorded in this slice.

## Final artifact

A pure image-resource lowering contract, Vulkan generation-owned image
materialization and descriptor writes, a two-node bootstrap graph, resize
restaging, and focused tests.

## Stop condition

Stop after native and MinGW validation proves ownership, failure rollback,
descriptor contents, VFS asset compilation, and resize restaging. Do not issue
image barriers, begin dynamic rendering, bind graph pipelines, or draw/dispatch
graph nodes.
