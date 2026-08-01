# R5 Render-Graph Layout Planning: Slice 4a Plan

Status: completed.

Date: 2026-08-01

## Objective and stop condition

Link every live node's shader contract into one graph-wide descriptor ABI and
lower validated SPIR-V metadata into deterministic descriptor-set and
push-constant layout plans. A staged graph owns the complete plan only after
all nodes link and lower successfully.

This slice stops at device-independent layout plans. It does not enable Vulkan
descriptor-indexing features, create descriptor-set or pipeline-layout handles,
allocate descriptor sets, create shader modules or pipelines, or execute the
graph.

## Shared and local sets

- Set 0 is shared by engine-provided resources across the complete graph.
- Set 1 is shared by bindless arrays across the complete graph.
- Set 2 is local to one executable node and contains graph-produced resources.
- Shared bindings are assigned lexically by semantic source, not by a node's
  local HLSL variable name.
- Two nodes may use different HLSL names for the same shared semantic. They
  receive the same physical binding.
- A shared semantic must have one descriptor set, kind, and cardinality across
  the graph. Conflicts reject the candidate transactionally.

The contract linker regenerates each node's HLSL macros after shared bindings
are assigned. Node-local set 2 bindings retain their deterministic local
assignment.

## Layout plans

The graph plan always contains shared set plans 0 and 1, including empty plans,
so later Vulkan pipeline layouts can preserve stable set indices. Every shader
node contains a set-2 plan and its reflected push-constant ranges.

Each descriptor binding records its kind, physical slot, scalar/fixed/runtime
array cardinality, and the union of consuming shader stages. Runtime arrays are
marked as requiring partially-bound, update-after-bind descriptor treatment;
their concrete descriptor capacity remains a device/runtime policy.

The lowering pass reuses `build_r5_program_layout` to reject cross-stage block
layout conflicts before producing a plan.

## Validation

- Prove graph-global assignment is deterministic across node order.
- Prove aliases of one builtin semantic share a binding.
- Reject incompatible declarations of one shared semantic transactionally.
- Merge shared stage visibility across nodes.
- Preserve node-local set-2 descriptors and push-constant ranges.
- Reject missing, duplicated, or incompatible compiled artifacts.
- Preserve the active graph and any prior output plan after lowering failure.
