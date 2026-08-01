# R5 JSON Render Graph: Slice 1 Implementation Plan

Status: approved design entering implementation.

Date: 2026-08-01

Approved design:
[`2026-08-01-r5-json-render-graph-design.md`](../specs/2026-08-01-r5-json-render-graph-design.md).

## Objective and stop condition

Add a pure semantic render-graph module to `xrRenderPC_R5Core`. It accepts a
root JSON document, modular node JSON documents, and a typed builtin-resource
catalog; it returns an immutable, deterministic dependency plan or actionable
diagnostics.

This slice stops after focused native tests and a serialized target build pass.
It does not load through VFS, mutate the active Vulkan renderer, generate HLSL
bindings, reflect SPIR-V, allocate graph resources, or record commands.

## Production changes

- Add `R5RenderGraph.{h,cpp}` with:
  - bounded JSON parsing without a new external dependency;
  - root, node, program, work, input, output, binding, and push-constant
    semantic structures;
  - strict modular-file reconciliation;
  - builtin/output symbol resolution and exact type validation;
  - mandatory `outputs.frame` validation;
  - reverse liveness and deterministic cycle-detecting topological order.
- Register the module in `xrRenderPC_R5Core`.
- Keep the existing Vulkan-specific `R5FrameRecipe` unchanged until a later
  lowering slice can replace it with evidence.

## Tests

- Add a focused `xray_r5_render_graph_tests` target.
- Cover valid modular compilation and shader-resource metadata preservation.
- Reject malformed JSON, duplicate keys/IDs, missing listed files, unlisted
  files, missing sources, type mismatches, cycles, and invalid final outputs.
- Verify dead nodes are absent and ordering is deterministic when input file
  order changes.

## Validation

1. Configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=1` if no suitable existing
   build tree is available.
2. Build only the new test target through `tools/run-heavy --`, maximum four
   jobs.
3. Run the focused test executable/CTest entry.
4. Run native and MinGW R5 source-contract checks if already configured and
   inexpensive.
5. Review the diff for schema ambiguity, parser bounds, diagnostics, ownership,
   and accidental Vulkan/runtime coupling.
