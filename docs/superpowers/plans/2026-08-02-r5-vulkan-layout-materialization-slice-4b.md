# R5 Vulkan layout materialization — slice 4b

## Objective

Turn the validated render-graph layout plan into owned Vulkan descriptor-set and
pipeline-layout handles. Admit only devices that expose the descriptor-indexing
features required by R5's bindless ABI.

## Expected outcome

- Physical-device selection and logical-device creation require and enable the
  Vulkan 1.2 descriptor-indexing features used by runtime descriptor arrays.
- Runtime arrays receive deterministic concrete capacities, clamped to the
  selected device's update-after-bind limits.
- A staged layout generation is all-or-nothing. A failed stage preserves the
  currently active and previously staged generations.
- Publication occurs only at a frame boundary. Replaced generations remain
  alive until the renderer explicitly reports their generation as GPU-safe.

## Final artifact

A small R5 Vulkan layout-owner module, focused unit tests using an injected
Vulkan call table, and the corresponding device-admission changes.

## Stop condition

Focused tests and an R5 build pass. This slice stops before descriptor-pool or
descriptor-set allocation, descriptor writes, shader modules, graphics/compute
pipelines, command recording, and render-graph execution.

## Policy

R5 requests 65,536 sampled images, 2,048 samplers, 4,096 storage images,
4,096 uniform buffers, and 65,536 storage buffers per runtime-array binding.
For each descriptor kind, the owner divides the applicable device limit across
all runtime bindings of that kind, then clamps each request to that share. A
zero resulting capacity rejects the candidate transaction.

Runtime bindings use partially-bound, update-after-bind, and
update-unused-while-pending semantics. Variable descriptor counts and null
descriptors are not part of this slice.
