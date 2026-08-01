# R5 bindless retirement — slice 4d

## Objective

Make bindless slot reuse and render-graph generation destruction follow the two
frame-in-flight fences instead of relying on manual retirement calls.

## Expected outcome

- Every successful graph submission receives a monotonically increasing serial
  and is associated with one of the two frame slots.
- The renderer reports a frame-slot fence completion immediately after its
  existing `vkWaitForFences` succeeds at frame begin.
- Publishing a replacement graph generation captures the latest submitted
  serial. The old generation remains alive until a completed fence proves that
  serial safe.
- Runtime-array slots in shared material set 1 have generation-aware handles.
  Released slots remain unavailable until their retirement serial completes.
- Active descriptor writes require a currently allocated slot. Reclaimed slots
  lose their prior occupancy record and can then be written again safely.

The serial model relies on R5's single ordered graphics submission queue. A
later completed submission therefore proves every earlier submission complete.

## Final artifact

An extension of the Vulkan layout/descriptor owner plus deterministic tests for
the two-fence state machine and slot lifetime rules.

## Stop condition

Focused tests and native/MinGW R5 builds pass. This slice stops before wiring
the owner into graph execution, resource-destruction callbacks, shader modules,
executable pipelines, command recording, and draw submission.
