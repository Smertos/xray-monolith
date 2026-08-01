# R5 JSON Render Graph Design

Status: approved in conversation on 2026-08-01.

## Objective

Replace R5's fixed, enum-based frame recipe over time with an R5-owned,
modular render graph. A root graph and one JSON document per executable node
describe typed inputs, outputs, shader-facing bindings, work streams, shader
programs, pipeline contracts, and the mandatory final frame source.

R5 is not required to preserve the R4 shader-recipe interface. R4 shader
sources may be copied into `r5/` as migration inputs, after which R5 owns and
modernizes them.

## Authoring model

- Each executable node is one JSON file with a stable `id`.
- Root and `nodeFiles` identities are safe paths relative to `$game_shaders$`;
  R5-authored graphs conventionally live under `r5/rendergraphs/`, where the
  layered VFS lets loose mod files override archived engine copies.
- Consumers own graph edges through `source: "producer.output"`.
- Producers declare named, typed outputs and never list consumers.
- Engine-provided typed imports live under `builtin.*`.
- Every root graph declares exactly one required `outputs.frame` source of
  type `image2d<present_color>`.
- The engine, not JSON, owns swapchain acquisition and presentation.
- One executable graphics node normally consumes one compatible draw stream
  and names one shader/pipeline family. Compatible nodes may later share a
  compiled dynamic-rendering scope without becoming one semantic node.

## Node contract

A node may describe:

- graphics, compute, or transfer execution;
- vertex, fragment, or compute source and entry points;
- a typed work stream such as `draw_stream<opaque_surface>`;
- uniform/storage buffers, sampled/storage images, bindless arrays, samplers,
  push-constant value providers, and execution-only resources;
- typed outputs and their lifetime/extent/binding roles;
- pipeline state needed by a later Vulkan lowering stage.

JSON is the semantic source of truth. The shader-contract compiler generates
the physical HLSL/Vulkan binding ABI from JSON, compiles SPIR-V, and uses
structural reflection to verify that the shader obeys the declared contract.
Reflection does not invent graph producers, lifetimes, attachment meaning,
history, fixed state, or indirect-work dependencies.

The generated physical descriptor ABI uses set 0 for engine-provided
non-bindless resources, set 1 for bindless arrays, and set 2 for resources
produced inside the graph. Sets 0 and 1 are linked across the complete graph;
their bindings are assigned lexically by semantic source so shared descriptor
sets remain compatible even when nodes use different HLSL variable names.
Set 2 is node-local and uses lexical shader resource names. Generated HLSL
attribute macros and structural SPIR-V validation keep shader declarations
synchronized with this JSON-owned ABI.

## Graph compilation

The semantic compiler:

1. parses the root and every listed node document;
2. rejects duplicate files, node IDs, ports, malformed JSON, and unsupported
   schema values;
3. builds a symbol table from builtins and `node.output` names;
4. resolves consumer sources and checks exact resource-type agreement;
5. requires a valid final-frame source;
6. walks backward from the frame source to remove dead nodes;
7. detects cycles and emits deterministic dependency order; and
8. publishes a new immutable graph only after the entire candidate succeeds.

Vulkan barriers, resource allocation, dynamic-rendering scopes, queues,
timeline retirement, and execution remain later lowering stages.

## Modes and conditions

Menu, loading, and world rendering use separate root graphs. Stable feature
settings may later compile structural variants. Frequently changing material
or visibility facts become bindless flags, GPU-classified draw streams, or
empty indirect workloads rather than graph rebuilds.

## Reload domains

- Shader reload recompiles HLSL against the current generated contract and
  rejects incompatible reflection while retaining the previous program.
- Graph reload parses all modular JSON, regenerates affected contracts,
  rebuilds dependent shaders/pipelines and the execution plan, and swaps the
  complete candidate at a frame boundary.

Both paths are transactional. Invalid candidates leave the current renderer
state untouched.

## Hardware floor

The primary renderer uses Vulkan 1.3 dynamic rendering, synchronization2,
descriptor indexing, buffer device address, timeline semaphores, and indirect
count drawing. Geometry uses hardware index fetching plus shader vertex
pulling. Mesh shaders and ray tracing are not dependencies; optional
alternative executors may be added later.

## Delivery slices

1. Semantic JSON parser and typed dependency compiler.
2. VFS loader, atomic graph reload, and developer diagnostics.
3. JSON-first shader binding generation plus SPIR-V validation/reflection.
4. Vulkan resource/synchronization lowering and dynamic-rendering execution.
5. Bindless resources/materials and streaming-safe retirement.
6. GPU scene, mega-buffers, vertex pulling, indirect streams, and compute
   culling.
7. R5 shader migration, family consolidation, effect subgraphs, and measured
   pass/pipeline optimization.

## First-slice stop condition

The first slice is complete when focused native tests prove successful modular
parsing, deterministic dependency ordering, final-frame liveness, and
rejection of malformed JSON, missing node files, missing producers, type
mismatches, duplicate IDs, cycles, and missing/invalid final outputs.
