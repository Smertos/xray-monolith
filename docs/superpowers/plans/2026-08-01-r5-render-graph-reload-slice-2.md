# R5 Render Graph Reload: Slice 2 Implementation Plan

Status: implementing the second slice of the approved R5 JSON render-graph design.

Date: 2026-08-01

## Objective and stop condition

Load a root graph and its declared node documents through an injected reader,
compile a complete candidate, and publish that candidate only through an
explicit frame-boundary operation. Add the engine adapter that reads these
documents from the layered `$game_shaders$` VFS.

This slice stops after the loader, pending/active state machine, VFS adapter,
diagnostics, and focused tests pass. It does not watch the filesystem, add a
console command, ship a default graph, generate shader bindings, or execute
the compiled graph through Vulkan.

## Production changes

- Expose strict root-document discovery so the loader can obtain `nodeFiles`
  without duplicating or approximating the JSON grammar.
- Add `R5RenderGraphRuntime` to `xrRenderPC_R5Core`:
  - read the root and every listed node through a callback;
  - preserve exact VFS identities in diagnostics;
  - parse and compile the complete candidate before retaining it;
  - keep active and pending graphs separate;
  - publish pending state only through an explicit boundary method;
  - retain the last good active graph after every load, parse, or compile
    failure.
- Add an engine-facing reader that normalizes separators and reads relative
  graph paths from `$game_shaders$`, preserving loose-file-over-archive VFS
  override behavior.

## Tests

- Prove reads occur in root-declared order through an in-memory VFS.
- Prove staging does not change the active graph.
- Prove explicit publication increments the active generation.
- Prove successful candidates can replace one another.
- Prove missing files, malformed JSON, and semantic compile failures preserve
  both the last good active graph and any already-staged valid candidate.
- Check diagnostics include the exact failing VFS identity.

## Validation

1. Compile the pure semantic/runtime tests with strict warnings and sanitizers.
2. Build the R5 test targets through `tools/run-heavy --` with at most four
   jobs.
3. Run the complete configured Linux R5 test suite.
4. Run the configured MinGW R5 target-closure and source-contract tests.
5. Review ownership, failure atomicity, path handling, and accidental Vulkan
   coupling before committing.
