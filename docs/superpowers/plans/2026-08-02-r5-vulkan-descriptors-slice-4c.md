# R5 Vulkan descriptors — slice 4c

## Objective

Allocate descriptor storage for a staged render-graph generation and support
validated descriptor writes without exposing a partially updated generation.

## Expected outcome

- R5 continues to use two frames in flight.
- Set 0 (engine and frame data) and set 2 (node-local graph data) receive one
  descriptor set per frame in flight.
- Set 1 (bindless materials) receives one shared descriptor set. It is not
  duplicated just because command submission is double-buffered.
- Each generation owns one update-after-bind-compatible descriptor pool.
- A failed pool creation or allocation rolls back the candidate generation and
  preserves the current staged and active generations.
- Descriptor batches are fully validated before one Vulkan update call. Pending
  generations can be initialized transactionally; active generations accept
  only explicitly named writes to unused slots.

## Final artifact

An extension of the Vulkan layout-generation owner and its injected-call tests.

## Stop condition

Focused tests and native/MinGW R5 builds pass. This slice stops before slot
allocation, occupied-slot replacement, shader modules, executable pipelines,
command recording, and render-graph execution.
