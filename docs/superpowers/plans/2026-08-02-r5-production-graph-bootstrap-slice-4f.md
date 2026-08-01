# R5 production graph bootstrap slice 4f

## Objective

Load an R5-owned bootstrap render graph through the production layered shader
VFS, compile and lower its shaders, and publish its Vulkan layouts through the
frame-boundary seam added in slice 4e.

## Expected outcome

- `R5RenderGraphRuntime` can transactionally stage and publish an optional
  external backend together with its immutable CPU graph.
- A failed graph compile or Vulkan layout stage preserves both the previous CPU
  pending graph and the previous Vulkan pending generation.
- A failed Vulkan publication preserves the CPU pending graph.
- Production R5 loads a modular bootstrap root, node, and HLSL source from
  `$game_shaders$/r5/rendergraphs/` after Vulkan initialization.
- Missing or invalid bootstrap assets produce an explicit warning and retain
  the existing legacy rendering path.
- Device shutdown resets the CPU graph runtime so a later device initialization
  starts a matching generation epoch.

## Final artifact

Transactional runtime backend hooks, one production bootstrap graph with one
full-screen graphics node, production initialization wiring, and focused
native/MinGW contracts and tests.

## Stop condition

Stop after production can compile, materialize, and publish the bootstrap graph
without recording or executing its node. Do not allocate graph images, write
resource descriptors, issue dynamic-rendering commands, or replace the legacy
R4-compatible frame path in this slice.
