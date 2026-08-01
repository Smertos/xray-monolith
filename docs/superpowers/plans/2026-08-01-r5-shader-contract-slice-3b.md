# R5 Contract-Aware Shader Compilation: Slice 3b Plan

Status: completed.

Date: 2026-08-01

## Objective and stop condition

Compile every stage declared by a live render-graph node through the existing
DXC-to-SPIR-V service, reflect the resulting module, and validate the complete
stage set against the node's generated JSON shader contract. A failed source
read, compile, reflection, or contract check must preserve the caller's prior
artifacts and the render graph's active and pending generations.

This slice stops after validated CPU-owned SPIR-V artifacts are attached to a
staged graph. It does not create Vulkan descriptor layouts, shader modules,
pipeline layouts, pipelines, or graph execution commands.

## Data flow

1. Read each program stage by its safe `$game_shaders$`-relative JSON path.
2. Prepend the node's generated HLSL contract macros to the stage source.
3. Compile with the declared entry point, the stage's Shader Model 6 profile,
   Vulkan 1.3 SPIR-V output, reflection names, and row-major packing.
4. Resolve includes through the existing R5 VFS include policy.
5. Reflect each successful SPIR-V object with `reflect_r5_spirv`.
6. Validate all reflected stages together against the JSON contract.
7. Publish the complete candidate artifact set only after every step succeeds.

## Runtime integration

`R5RenderGraphRuntime` accepts an optional graph shader compiler. Without one,
reload continues to parse, compile, and generate contracts only. With one,
stage compilation is part of the same transactional candidate reload and the
pending graph owns all validated SPIR-V bytes and reflection metadata.

## Validation

- Compile real HLSL with the vendored DXC and validate reflected bindings.
- Compile real vertex and fragment stages and validate attachment locations.
- Reject a shader that ignores or contradicts its generated binding contract.
- Reject missing stage sources and compile errors with source-specific
  diagnostics.
- Prove failed compilation preserves prior output artifacts and graph state.
- Build and test Linux R5, then compile the MinGW R5 target and source contracts.
