# R5 JSON Shader Contract: Slice 3a Implementation Plan

Status: completed.

Date: 2026-08-01

## Objective and stop condition

Compile each executable node's JSON resource declarations into a deterministic
Vulkan/HLSL binding contract and validate reflected SPIR-V metadata against
that contract. JSON remains the semantic source of truth.

This slice stops after physical binding assignment, generated HLSL attribute
macros, and structural validation of stages, entry points, descriptors, push
constant members, and fragment attachment outputs. It does not invoke DXC,
rewrite shader bodies, create Vulkan layouts, or connect graph execution.

## Physical ABI

- Set 0 contains engine-provided non-bindless resources.
- Set 1 contains bindless descriptor arrays.
- Set 2 contains resources produced inside the graph.
- Initial per-node bindings are assigned lexically by shader resource name.
  Graph linking later reassigns shared sets 0 and 1 by semantic source while
  retaining node-local lexical assignment for set 2.
- Every live shader input and output must declare a binding contract; authors
  use the explicit `execution` class only for non-descriptor dependencies.
- Generated HLSL exposes one `[[vk::binding(binding, set)]]` macro per
  resource and a push-constant attribute macro when required.
- JSON visibility controls which compiled stages must reflect each resource.

## Validation

- Every JSON program stage must have exactly one reflected module with the
  declared entry point.
- Every visible descriptor must match set, binding, HLSL name, descriptor
  kind, and scalar versus unbounded-array cardinality.
- Undeclared reflected descriptors are rejected.
- Push-constant presence and member names must match JSON visibility and
  values.
- Fragment color outputs must match declared locations. DXC derives their
  reflected `OpName` values from HLSL semantics, not JSON graph-port names.
- Failed generation or validation returns diagnostics without replacing the
  caller's prior contract.

Block byte sizes and member offsets remain reflection evidence in this slice;
JSON does not yet contain enough physical type-layout information to declare
or validate them.
