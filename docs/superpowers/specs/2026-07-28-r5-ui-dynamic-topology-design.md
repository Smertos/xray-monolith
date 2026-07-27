# R5 UI Dynamic Topology Design

## Objective

Use Vulkan 1.3 dynamic primitive topology to remove redundant R5 UI pipeline
variants without changing world, terrain, tree, LOD, or compose rendering.

## Current State

R5 creates four UI graphics pipelines. They share shaders, vertex input,
rasterization, depth, blending, layout, and subpass; only primitive topology
differs:

- triangle list;
- triangle strip;
- line list;
- line strip.

Viewport and scissor are already dynamic. The shared pipeline construction
state is also reused by non-UI pipelines, so primitive topology must not be
added to the global dynamic-state list.

## Design

Create one UI pipeline per Vulkan topology class:

- triangle-class pipeline, created with triangle-list topology;
- line-class pipeline, created with line-list topology.

Both UI pipelines add `VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY` to their own
dynamic-state declaration. Immediately before each UI draw,
`record_ui_draw()` sets the exact list or strip topology carried by `UiDraw`.

`bootstrap_ui_pipeline()` maps list and strip topologies to their class
pipeline. Validation checks that the handle belongs to the requested topology
class rather than requiring the pipeline's creation topology to equal the draw
topology.

This two-pipeline design is portable across the Vulkan 1.3 hard floor.
Cross-class changes through one pipeline require
`dynamicPrimitiveTopologyUnrestricted`, which Vulkan 1.3 does not guarantee.

## Alternatives Rejected

### Add dynamic topology to every R5 pipeline

The current dynamic-state structure is shared during pipeline construction.
Adding topology there would require every world, deferred, tree, LOD, compose,
and UI draw to set primitive topology. It expands the validation surface while
only UI currently benefits.

### Require extended dynamic state 3 and use one UI pipeline

This would weaken portability for one additional saved pipeline. Optional
extension probing and fallback ownership are not justified for this slice.

### Keep four pipelines

This preserves the status quo but does not exercise the Vulkan 1.3 dynamic
state path or reduce redundant pipeline creation.

## Failure Handling

Pipeline creation remains transactional with swapchain creation. Either UI
class pipeline failing causes the replacement swapchain payload to be cleaned
up exactly as today. Draw validation rejects invalid topology values, stale
handles, and handles from the wrong topology class.

## Validation

- Unit-test topology-to-class mapping and list/strip membership.
- Run the focused R5 Vulkan core and shader-runtime tests.
- Build `AnomalyR5.exe` through the serialized MinGW R5 build lane.
- Launch the disposable Anomaly smoke root and verify main-menu UI rendering,
  save loading, and absence of Vulkan/R5 recording errors.

## Stop Condition

The implementation is complete when R5 owns two UI pipelines, records the
exact topology dynamically for every UI draw, passes focused tests and the
full R5 build, renders the smoke UI correctly, and leaves non-UI pipelines
unchanged.
