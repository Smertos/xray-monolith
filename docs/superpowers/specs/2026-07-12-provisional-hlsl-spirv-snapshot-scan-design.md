# XRA-137 Provisional HLSL-to-SPIR-V Snapshot Scan Design

Status: approved — 2026-07-12, design commit `5f9bc30de094c22c71a4893fbac24ea86597883e`.
User approval: the user approved this written design for implementation planning.

Date: 2026-07-12

Program hierarchy: `XRA-104` -> `XRA-137`, with completed workflow guidance
in `XRA-143`, existing foundation work in `XRA-138` through `XRA-142`, and
execution children `XRA-144` through `XRA-150`.

Design provenance: `docs/superpowers/workflows/r5-shader-snapshot-scan-design.workflow.js`,
OmegaCode run `wf_695a83225013` at
`~/.omegacode/runs/wf_695a83225013/result.json`

## Purpose and boundary

XRA-137 designs a future, read-only static scan of the already-unpacked shader
snapshot at `_build/runtime/unpacked-anomaly-shaders/shaders`. It is a way to
record what a named HLSL source, entry point, macro tuple, resolver closure,
and pinned compiler produce in one deliberately narrow lane. It is not an R5
implementation, a shader port, or a claim that the snapshot represents the
effective runtime shader corpus.

The snapshot is a provisional input. It must not be unpacked again, changed,
or treated as proof of archive/loose-overlay winner selection. The scan does
not establish runtime permutation coverage, R4 parity, R5 descriptor or
pipeline-layout compatibility, device feature support, host packing, linked
stage-interface compatibility, rendering behavior, or zero-gap coverage.
In particular, a terminal record must never be labelled “R5 compatible”.

Local inventory evidence is intentionally only inventory evidence: the
snapshot currently contains 948 files, 449 below `r3`, 357 R3 files with a
stage suffix, 73 headers, and 167 Lua `.s` recipes. Stage-suffixed files are
candidates, not automatically compilable jobs. The tracked loose repository
shaders are not a substitute for this snapshot because they do not contain its
full include closure.

The implementation order is R3 first. R2 and then R1 are separate follow-on
lanes and may begin only after every selected R3 candidate attempt has one
final outcome.
Neither legacy lane inherits R3 compiler, entrypoint, macro, or resolver
assumptions without its own evidence-backed materialization policy.

## Evidence that constrains the design

R3 exposes `getShaderPath()` as `r3\\` in
[`r3.h`](../../../src/Layers/xrRenderPC_R3/r3.h). Its current D3D compiler
path passes a custom `ID3DInclude` to `D3DCompile` in
[`r3.cpp`](../../../src/Layers/xrRenderPC_R3/r3.cpp). For each include literal,
that handler first opens `r3\\<literal>` below `$game_shaders$`, then falls back
to `<literal>` below the same alias. It ignores both `IncludeType` and parent
source location. This is the only observed include behavior that the R3
snapshot resolver may emulate.

Lua recipes such as
[`accum_volumetric.s`](../../../_build/runtime/unpacked-anomaly-shaders/shaders/r3/accum_volumetric.s)
associate shader names and render-state construction, but do not by themselves
prove an entry point, effective define tuple, requested runtime target, or
runtime reachability. The existing R5 migration design remains authoritative
for the eventual `ShaderCorpus` and R5 parity contracts; this document only
defines a provisional input-evidence lane.

## Required lane and toolchain policy

The first lane is named `xra137-r3-vulkan11-sm6-static`. It compiles only
evidence-materialized R3 jobs to Vulkan 1.1 SPIR-V using Shader Model 6
profiles. Its scan profiles are exactly one of `vs_6_0`, `ps_6_0`, `gs_6_0`,
`hs_6_0`, `ds_6_0`, or `cs_6_0`. A scan profile is a DXC target for this
analysis, never a statement about the target requested by the R3 D3D runtime.

DXC is obtained only from an official Microsoft DirectXShaderCompiler release.
Before any run, the selected release URL and tag, asset filename, asset SHA-256,
license/provenance, `dxc --version`, hashes of `dxc`, `libdxcompiler`,
`libdxil`, and every loaded DXC dependency are recorded in the immutable
toolchain manifest. The scanner invokes a pinned `IDxcCompiler3` harness with
its own `IDxcIncludeHandler`; it does not substitute CLI include-directory
search or another HLSL frontend. A local absence of DXC is a preflight failure,
not permission to substitute `glslangValidator`.

The toolchain manifest has a content-addressed `toolchain_id`. It includes the
official release provenance, every executable/library/dependency hash, the
DXC version output, harness binary hash, target-environment policy hash, and
the hashes of SPIRV-Tools, SPIRV-Reflect, and the fact-parser adapter used by
the run. A compiler or library update necessarily makes a different
`toolchain_id`.

Every materialized job supplies the ordered compiler argument list. The R3
baseline contains these fixed semantics:

```text
-E <evidence-backed entry point>
-T <stage>_6_0
-HV 2018 -Zpr -Od
-spirv -fspv-target-env=vulkan1.1 -fspv-reflect
```

The baseline does not use `-fvk-use-dx-layout`, descriptor binding shifts,
`-fvk-bind-register`, an extension allow-list, inferred defines, or an
unrecorded default. It starts with DXC's default Vulkan layout behavior solely
to produce static facts. It does not approve that layout for R5. DX-layout,
scalar-layout, descriptor remapping, and R5 host ABI choices are separately
named future decisions.

`spirv-val` from the same pinned SPIRV-Tools release validates each emitted
module with `--target-env vulkan1.1`. Its executable/library hashes and exact
version output are part of `toolchain_id`; a validator pass is necessary
evidence, not a completeness or runtime-compatibility proof.

## Canonical policy and identity encoding

Before discovery, the scanner writes an immutable `policy-manifest.json` into
the run. It declares `xra137.policy.v1`; the ASCII snapshot-path rule;
candidate classifier; materialization-record schema; R3 resolver and
include-trace semantics; fixed compiler arguments; target environment; output
schemas; artifact list; cache schema; and final-outcome precedence. The
manifest is serialized under [RFC 8785 JSON Canonicalization Scheme
(JCS)](https://www.rfc-editor.org/rfc/rfc8785) and its `policy_id` is
`SHA-256("xra137.policy.v1\\0" + UTF-8(JCS(policy-manifest)))`. All identity
documents in this design use RFC 8785 JCS, UTF-8, and SHA-256; “canonical
JSON” means this exact rule.

Every identity field is present. A known applicable value uses its native JSON
value; a known-but-inapplicable value is JSON `null`; and a not-yet-known factual
value is the exact object `{ "state": "unknown" }`. No identity-relevant
field is omitted, inferred, or represented by an empty string. Ordered
sequences are JCS arrays whose order is declared by this document; objects do
not carry semantic insertion order.

The concrete schema identifiers are `xra137.run.v1`, `xra137.snapshot.v1`,
`xra137.policy.v1`, `xra137.candidate.v1`, `xra137.materialization.v1`,
`xra137.attempt.v1`, `xra137.job.v1`, `xra137.result.v1`,
`xra137.reflection.v1`, `xra137.facts.v1`, `xra137.index.v1`, and
`xra137.report.v1`, plus `xra137.discovery.v1`, `xra137.trace.v1`, and
`xra137.include.v1`. The serialized JSON path mappings are:

| Serialized path | Schema identifier and mapping |
| --- | --- |
| `policy-manifest.json` | `xra137.policy.v1` |
| `run.json` | `xra137.run.v1` |
| `snapshot-tree.json` | `xra137.snapshot.v1` |
| `discovery/r3.json`, `discovery/r2.json`, `discovery/r1.json` | `xra137.discovery.v1`; the `lane` field is respectively `r3`, `r2`, or `r1` |
| `attempt.json` | `xra137.attempt.v1` |
| `artifacts/include-trace.json` | `xra137.trace.v1`; ordered prepass include-handler trace |
| `jobs/<job-id>.json` | `xra137.job.v1` |
| `results/<job-id>/<result-id>/includes.json` | `xra137.include.v1`; materialized result include closure |
| `reflection.json` | `xra137.reflection.v1` |
| `spirv-facts.json` | `xra137.facts.v1` |
| `result.json` | `xra137.result.v1` |
| `index.jsonl` records | `xra137.index.v1` per JSON line |
| `report.json` | `xra137.report.v1` |

Every serialized JSON document and every JSONL record carries its mapped schema
identifier. Any change to a schema's semantic meaning or to identity
interpretation bumps the relevant identifier/version. That new
identifier/version is included in the applicable identity document and
therefore changes its hash and cache key; an older schema result is never
selected as equivalent.

## Sealed snapshot, candidates, and jobs

The scanner first creates `snapshot-tree.json` from regular files only. This
P0 lane accepts only logical paths whose bytes are ASCII; a path containing a
byte above `0x7f` fails snapshot sealing with `snapshot_path_non_ascii`.
Each accepted entry records its forward-slash logical path, byte length,
SHA-256, exact path key, and `case_fold_key`. `case_fold_key` is derived only
by replacing each ASCII byte `A` through `Z` with `a` through `z`; it is never
used for lookup. A duplicate `case_fold_key` fails sealing with
`logical_path_case_collision`, and no case-fold winner is selected.

The tree digest is:

```text
SHA-256("xra137-snapshot-tree-v1\\0" +
  each file in bytewise logical-path order:
    UTF-8(path) + "\\0" + SHA-256(file bytes))
```

Before every read of a source or selected include, the scanner reads its bytes
from the sealed snapshot, checks both byte length and SHA-256 against that
entry in `snapshot-tree.json`, and supplies only those verified bytes to the
trace or compiler harness. The root source and every include are checked on
every read; a verified byte buffer is not authorization to reread the path
without checking it again. A missing entry, length mismatch, or hash mismatch
stops the run with `snapshot_changed`.

At the end of a run that has otherwise completed, the scanner rebuilds and
hashes the entire tree using the same regular-file, ASCII, length, and hash
rules. Only an identical final tree digest permits publication. All job
artifacts, cache-hit references, indexes, and reports remain private to
`runs/<run-id>` until that rehash succeeds. A failed, cancelled, interrupted,
or mutated run promotes no result, index, report, or artifact to the shared
cache; its private diagnostic files may remain solely for local investigation.

Discovery creates the following distinct records:

- `stage_candidate` for a file ending in `.vs`, `.ps`, `.gs`, `.hs`, `.ds`, or
  `.cs`, including its suffix-derived possible stage;
- `header_input` for `.h` files; and
- `recipe_input` plus source-location associations for Lua `.s` files.

Candidates, headers, and recipes are snapshot evidence. None is an error just
because it lacks a standalone entry point. A candidate attempt is created for
each frozen materialization record, or for exactly one synthetic record with
`frozen_materialization: null` when no frozen record exists. A candidate can
therefore have several attempts, but each attempt has exactly one candidate
final outcome. A job is created only after an attempt has a frozen record with
the source path and hash, actual stage, evidence-backed entry point, ordered
macro sequence, engine-requested/effective target fields using the explicit
encoding above, and selected static scan profile. `main` is used only where
that record proves it. Nonmaterialized candidates and attempts remain
descriptive evidence rather than false “incompatible shaders”.

`candidate_id`, `materialization_id`, `attempt_id`, `job_id`, and `result_id`
are intentionally different:

- `candidate_id` hashes the JCS `xra137.candidate.v1` document containing
  `policy_id`, snapshot digest, logical path, source hash, and candidate
  classifier;
- `materialization_id` hashes the JCS `xra137.materialization.v1` document,
  including its candidate, evidence references, and `frozen_materialization`
  (the frozen record or explicit `null`) with all known/null/unknown fields;
- `attempt_id` hashes the JCS `xra137.attempt.v1` document containing the
  materialization identity, verified root source, pinned
  toolchain/resolver/policy identities, and ordered trace arguments, but no
  include closure, `job_id`, `result_id`, cache path, or compile result;
- `job_id` hashes the JCS `xra137.job.v1` document below only after a
  successful fresh include trace; and
- `result_id` hashes the JCS `xra137.result.v1` document containing
  `attempt_id`, `job_id`, `terminal_axis`, `final_outcome`, and the ordered
  artifact-hash array. No `result_id` exists for a failed trace.

`xra137.job.v1` includes, at minimum:

```text
schema_id, policy_id, snapshot_tree_digest,
candidate_id, materialization_id, attempt_id, source_logical_path, source_sha256,
renderer_lane, actual_stage, entry_point,
engine_requested_target, engine_effective_target, scan_profile,
ordered_macros[{index,name,value}], ordered_dxc_arguments,
toolchain_id, resolver_harness_id, include_trace_id,
include_closure[{edge_index, including_path, include_literal,
                 probe_paths, selected_path, selected_sha256}],
include_closure_digest
```

`include_closure` is ordered by the monotonically increasing include-handler
call index. Its digest is `SHA-256("xra137-include-closure-v1\\0" +
UTF-8(JCS(include_closure)))`. `xra137.result.v1.artifact_hashes` is an array
of `{ ordinal, relative_path, sha256 }`, sorted by bytewise ASCII
`relative_path` and numbered from zero; duplicate paths are invalid. Thus an
artifact set has one identity independent of filesystem enumeration order.
`toolchain_id`, `resolver_harness_id`, `policy_id`, `include_trace_id`, and
the resolved include closure are cache-selection inputs, not report-only
metadata. Any altered compiler, library, policy, resolver binary, resolver
semantics, include edge, selected file, or include hash creates a different
`job_id` and cannot reuse a prior result.

## Deterministic include-trace prepass

After materialization and after computing its `attempt_id`, but before
computing `job_id` or looking in the compile result cache, the scanner runs a
fresh include-trace prepass. It invokes the
same pinned `IDxcCompiler3` binary, the same compiled harness, the same custom
`IDxcIncludeHandler`, the same verified root source bytes, the same ordered
entry-point/profile/macro arguments, and the same resolver policy as the later
compile. The only permitted transformation is replacing SPIR-V emission with
DXC preprocessing mode; no CLI include-directory search, alternate frontend,
or cached preprocessed output is allowed.

The prepass writes these run-private artifacts before any cache lookup:

```text
attempts/<candidate-id>/<attempt-id>/artifacts/include-trace.json
attempts/<candidate-id>/<attempt-id>/artifacts/include-trace-diagnostics.txt
attempts/<candidate-id>/<attempt-id>/artifacts/preprocessed.hlsl
```

`include-trace.json` contains the ordered include-handler call records, both
probes and their existence, selected path/hash where present, the root-source
hash, resolver and toolchain identities, and `include_closure_digest`.
`include-trace-diagnostics.txt` contains DXC's complete preprocess diagnostics
in UTF-8; `preprocessed.hlsl` is retained only as an audit artifact. A resolver
or preprocessing failure produces the candidate attempt's final outcome
without a cache lookup, job, or result identity.
On a successful trace, `include_trace_id` is the JCS hash of the trace identity
excluding the generated artifact hashes, and the closure digest becomes an
input to `xra137.job.v1`.

The trace has no `job_id`, result identity, cache path, or compile-result input;
it is derived solely from sealed inputs, the materialization record, and pinned
policy/toolchain identities. This ordering prevents the include closure from
depending on the identity that contains it. Every candidate attempt repeats the
trace, including a later cache hit; a prior compile result is never reused to
avoid or replace it. A failed trace is recorded only in its run-private attempt
directory, with its candidate `attempt_id`, final outcome, and trace-artifact
hashes. It has no `job_id` or `result_id` and is never eligible for shared-cache
promotion.

## Exact R3 include-emulation boundary

The R3 resolver is deliberately smaller than an engine VFS and does not claim
to reproduce it. Given an include literal, it performs exactly two ordered
snapshot probes:

```text
1. r3/<include literal>
2. <include literal>
```

Backslashes are represented as forward slashes solely when mapping the observed
Windows-style string to the snapshot's forward-slash logical-path namespace.
Beyond that representation mapping, lookup is exact-path only: it performs no
case folding, lexical `.` or `..` cleanup, parent-directory resolution,
include-type distinction, search-directory expansion, alias resolution,
archive lookup, host-filesystem fallback, or “nearest match” selection. An
absolute path, root escape, malformed literal, missing exact probe, or cycle
is an explicit resolver checkpoint failure. Two different exact snapshot paths
are never collapsed into one logical include.

The resolver records the literal, both probes, each probe's existence, the
selected exact path, and selected file hash. It ignores the parent-source and
include-type inputs because the observed R3 handler ignores them; this is an
R3-only emulation decision, not a general HLSL rule. `resolver_harness_id`
contains the resolver source revision, compiled-binary hash, and
resolver-policy hash. R2 and R1 must not use this resolver until their own
source evidence and policy pin are reviewed.

## Compile, validation, reflection, and SPIR-V facts

Each candidate attempt follows one data flow:

```text
sealed snapshot -> candidate -> materialization -> deterministic include trace
-> `xra137.job.v1`/cache lookup -> exact R3 resolver and DXC SPIR-V
-> spirv-val -> SPIRV-Reflect + SPIRV-Tools fact parser
-> one candidate-attempt final outcome and immutable artifacts
```

DXC must emit a non-empty module. `spirv-val` must accept the exact module
under Vulkan 1.1. SPIRV-Reflect then extracts structural module facts:

- entry point and execution model/modes, including compute local size;
- descriptor bindings, descriptor kinds, sets, bindings, array dimensions and
  counts, image dimensions, and reflected type information;
- buffer blocks and recursive members, offsets, array/matrix strides,
  row/column-major decorations, and block sizes;
- stage inputs and outputs, locations, components, builtins, types, and
  interpolation decorations; and
- push-constant blocks and ranges.

SPIRV-Reflect is not used to enumerate `OpExtension`: it cannot provide that
fact. A separate pinned SPIRV-Tools fact-parser adapter parses the exact binary
with the pinned SPIRV-Tools API and records ordered `OpCapability` and
`OpExtension` instructions, their operands, and relevant raw storage/access
decorations. Its source revision, adapter binary hash, SPIRV-Tools library
hash, parser policy hash, and output-schema hash are part of `toolchain_id`.
Raw disassembly may be retained as an audit artifact, but is not the source of
truth for those facts.

Descriptor access normalization is deliberately unfrozen. The artifacts retain
raw reflected descriptor type/storage facts and raw `NonReadable`/`NonWritable`
decorations when present. They do not invent a normalized read/write/atomic
classification, compare one to an R5 policy, or turn absent decorations into a
semantic access claim. Extension and capability facts are similarly recorded
without an allow-list or compatibility judgment.

## Outcomes, checkpoints, and interpretation

Every run and candidate attempt has exactly one `final_outcome` and one
`terminal_axis`. `final_outcome` is mutually exclusive within its subject type;
it is the only field used for final-outcome denominators. Run terminal axes are
`preflight`, `snapshot`, `admission`, or `control`; candidate-attempt terminal
axes are `materialization`, `trace`, `compiler`, `validation`, or `facts`. A
successful attempt's terminal-axis/final-outcome pair is included in its
`xra137.result.v1` document.

Each record also contains `checkpoints`, a fixed per-axis map with the values
`not_started`, `passed`, `failed`, or `not_applicable`. Checkpoints preserve
facts such as `include_resolved`, `spirv_emitted`, and `spirv_validated`; they
are not final outcomes and do not make the taxonomy multi-terminal. Cache
lookup additionally records exactly one nonterminal `cache_event`:
`not_checked`, `cache_hit`, `cache_miss_absent`, `cache_rejected_incomplete`,
`cache_rejected_corrupt`, or `cache_rejected_identity_conflict`. Every
`cache_rejected_*` event is a failed cache checkpoint that forces a cache miss
and fresh execution; that fresh execution supplies the candidate attempt's
final outcome.

Precedence is deterministic when more than one condition is observed. During
materialization, schema validation comes first: an invalid record is
`materialization_record_invalid`. Otherwise, missing or unproven materialization
facts are checked in this order: actual stage (`stage_unresolved`), entry point
(`entrypoint_unresolved`), ordered macros (`macro_profile_unfrozen`), then
requested/effective target (`target_unfrozen`). The first applicable outcome
wins; the other missing facts remain in their checkpoints and diagnostics.
These are the only materialization outcomes; a later trace failure remains a
candidate-attempt outcome and is never promoted to a run outcome.

At run finalization, the coordinator applies this total precedence to conditions
recorded before finalization: accepted cancellation (`cancelled`), observed
interruption when no cancellation was accepted (`interrupted`), snapshot
failures in this order (`snapshot_path_non_ascii`,
`logical_path_case_collision`, `snapshot_changed`), preflight failures in this
order (`preflight_tool_missing`, `preflight_tool_mismatch`), admission failure
(`phase_admission_failed`), successful completion (`run_completed`), and finally
the fallback run failure (`run_failed`). Cancellation or interruption observed
after successful finalization does not replace `run_completed`. This ordering
does not create any additional outcome names.

Cache events are checkpoints only and never participate in either final-outcome
taxonomy. For one lookup, the coordinator records exactly one event using this
order when multiple cache entries are encountered:
`cache_rejected_corrupt`, `cache_rejected_incomplete`,
`cache_rejected_identity_conflict`, `cache_miss_absent`, then `cache_hit`;
`not_checked` is used only when no lookup is permitted. A rejected event forces
fresh execution, while a hit reuses the immutable result's terminal outcome.

| Subject | Mutually exclusive final outcomes |
| --- | --- |
| Run | `run_completed`, `preflight_tool_missing`, `preflight_tool_mismatch`, `snapshot_path_non_ascii`, `logical_path_case_collision`, `snapshot_changed`, `phase_admission_failed`, `interrupted`, `cancelled`, `run_failed` |
| Candidate attempt | `stage_unresolved`, `materialization_record_invalid`, `entrypoint_unresolved`, `macro_profile_unfrozen`, `target_unfrozen`, `include_missing`, `include_cycle`, `include_path_invalid`, `resolver_failed`, `dxc_invocation_failed`, `dxc_compile_failed`, `spirv_validation_failed`, `reflection_failed`, `reflection_schema_invalid`, `facts_parser_failed`, `facts_schema_invalid`, `static_facts_recorded` |

The vocabulary above is exhaustive. `preflight_tool_missing` and
`preflight_tool_mismatch` are run-level failures that abort before any candidate
attempt or job exists. `phase_admission_failed` is a run-level failure whose
required `phase` is `r2` or `r1`; it creates no jobs for that phase. A candidate
attempt gets `stage_unresolved`, `entrypoint_unresolved`,
`macro_profile_unfrozen`, or `target_unfrozen` when, respectively, its actual
stage, entry point, ordered macros, or requested/effective target cannot be
proven in its materialization record. `materialization_record_invalid` means
that the record is present but violates `xra137.materialization.v1`; it is not
a synonym for a missing field. The scanner evaluates and retains every
checkpoint even when an earlier outcome wins. Only a successful trace creates
a `job_id`; only an execution that reaches an immutable complete result creates
a `result_id`. A candidate may have several attempts, so a candidate count is
never substituted for a candidate-attempt or job count.

The report has separate denominators for snapshot files, stage candidates,
headers, recipes, recipe associations, frozen materialization records,
candidate attempts, jobs, emitted modules, validated modules,
reflection-complete modules, and fact-parser-complete modules. The
mutually-exclusive final-outcome sum/reconciliation applies only to the two
subjects with final-outcome taxonomies above: run records and candidate-attempt
records. Run final-outcome counts sum to the number of runs, and
candidate-attempt final-outcome counts sum to the number of candidate
attempts. Snapshot files, stage candidates, headers, recipes, recipe
associations, frozen materialization records, jobs, and module stages are
metric/checkpoint counts, not final-outcome subjects. Their explicit
reconciliation is by record
membership: snapshot files count every sealed regular file; each discovery,
association, and materialization denominator counts its own records; jobs
count attempts with a successful trace and a `job_id`; emitted modules count
jobs with non-empty DXC output; validated modules are the emitted-module
subset accepted by `spirv-val`; reflection-complete modules are the validated
subset with schema-valid reflection; and fact-parser-complete modules are the
validated subset with schema-valid fact output. Checkpoint and cache-event
counts may overlap and are labeled as such. A reused cache result contributes
once to that run's job denominator and candidate-attempt final outcome, never
to another run's index. The report must not combine candidates,
materializations, and jobs or present a percentage as runtime coverage.

`static_facts_recorded` requires non-empty DXC output, Vulkan-1.1 validator
acceptance, schema-valid SPIRV-Reflect output, schema-valid SPIRV-Tools fact
output, and a complete immutable artifact set. It means only that static facts
for this frozen job were recorded. It is not a layout-policy pass, extension
policy pass, access-policy pass, pipeline-layout pass, or R5-compatible claim.

Binding collisions, push-constant count, capabilities, extensions, layout
facts, and raw access decorations are reportable facts and future policy inputs.
They are not acceptance gates while those R5 policies remain unfrozen.

## Artifacts, cache, and resume

The future scanner writes only its explicit output root. One run has this
layout:

```text
_build/xra137/runs/<run-id>/
  run.json
  snapshot-tree.json
  discovery/{r3,r2,r1}.json
  attempts/<candidate-id>/<attempt-id>/
    attempt.json
    artifacts/{include-trace.json,include-trace-diagnostics.txt,preprocessed.hlsl}
    index.jsonl
    report.json
    report.md
  jobs/<job-id>.json
  results/<job-id>/<result-id>/
    module.spv
    dxc-diagnostics.txt
    spirv-val.txt
    includes.json
    reflection.json
    spirv-facts.json
    raw-id.spvasm
    result.json
  index.jsonl
  report.json
  report.md

_build/xra137/cache/v1/<job-id>/complete/<result-id>/...
```

`run.json` records the command, immutable policy manifest and `policy_id`,
toolchain and resolver identities, snapshot location/digest, output root, host
identity, and clean implementation-worktree revision.

Each newly executed result is assembled in a job-local scratch directory below
its run, hashed, schema-validated, synced, atomically moved to that run's
`results/<job-id>/<result-id>/`, and appended by one coordinator to the
run-local `index.jsonl`. It is not promoted to `cache/v1` at that point. A
partial directory, missing hash, invalid schema, or missing run-local index
record is not publishable.

After its mandatory fresh trace and `job_id` computation, a resume may reuse
only a complete, schema-valid shared-cache result whose `job_id`, `result_id`,
and every referenced artifact hash match. For every such hit, the coordinator
records `cache_event: cache_hit` and appends a new run-local and attempt-local
`index.jsonl` record with the immutable cache path, `job_id`, `result_id`,
final outcome, terminal axis, and complete artifact-hash array. The record is
this run's sole accounting entry for that hit. A cache hit never mutates the
cached/source result, the source run's index, or any source-run artifact; the
consuming run appends exactly one run-local cache-hit index entry and counts it
once. An attempt-local mirror is allowed for the attempt record but is not a
second run-level accounting entry.

Only after the final whole-tree rehash succeeds may the coordinator promote
new run-private results to `cache/v1/<job-id>/complete/<result-id>/` and
publish the run's index and reports. A partial directory, missing hash, invalid
schema, or unindexed shared record records `cache_rejected_incomplete` or
`cache_rejected_corrupt`, as applicable, then forces a fresh execution.
Conflicting complete results for one identity are retained for investigation,
record `cache_rejected_identity_conflict`, and also force fresh execution;
none is silently selected. These cache events are never final outcomes. No
failed, cancelled, interrupted, or mutated run performs any shared-cache
promotion or publication.

## Isolation and operation sequencing

The current development worktree contains unrelated NVTT/CMake/solution work.
XRA-137 must neither modify nor derive scanner inputs from those changes. A
future implementation runs its scanner and harness from a dedicated clean,
recorded worktree and receives the sealed snapshot through an explicit,
read-only input path. The active dirty worktree is not a scanner execution
root. The snapshot, source tree, and canonical game installation remain read
only. Scanner-owned writes are permitted only below `_build/xra137`. The sole
exception is `tools/run-heavy` Git-common-dir bookkeeping in
`xray-heavy-operations.jsonl` and `xray-heavy-runtime/`; it is not scanner
output and no other write is permitted during a run.

All future bulk scan invocations go through the root's sole `heavy_ops` agent,
one command at a time:

```text
tools/run-heavy -- <xra137-scanner invocation>
```

R3 starts with exactly one scanner worker. The pilot records peak memory,
CPU, wall time, temporary and retained disk use, output rate, and failure
recovery behavior under that limit. The root may approve no more than two
workers only after that evidence bounds resource use. A scanner run never
overlaps a build, archive operation, or other bulk shader operation. All
selected R3 jobs must have final outcomes before R2 is admitted; selected R2
jobs must have final outcomes before R1 is admitted.

## Validation plan

Implementation validation proceeds in three gates.

1. **Deterministic tests.** Small synthetic fixtures verify snapshot tree
   hashing and change detection; candidate-versus-job accounting; exact
   two-probe R3 resolution; case-sensitive miss behavior; include cycles and
   invalid paths; `xra137.job.v1` identity changes for toolchain, resolver, macro, and
   include-closure changes; artifact schema validation; atomic publication;
   cache rejection; SPIRV-Reflect extraction; and SPIRV-Tools capability and
   extension fact extraction.
2. **R3 pilot.** A reviewed materialization manifest supplies only jobs whose
   stage, entry point, and macro sequence have evidence. The pilot covers each
   materialized R3 stage represented by that manifest, with include-heavy and
   binding-sensitive examples where they exist. It establishes the one-worker
   resource envelope and demonstrates interruption/resume without changing
   the snapshot. If no job for a stage is materialized, it remains a discovery
   result rather than a fabricated compile.
3. **R3 full scan, then legacy admission.** The full scan processes every
   materialized R3 candidate attempt to one final outcome and publishes its distinct
   denominators and fact artifacts. Only then can separately reviewed R2 and
   R1 materialization manifests, resolver policies, pilots, and full scans be
   scheduled in that order.

The validation evidence proves reproducibility and honest static accounting,
not R5 readiness. R5 descriptor conventions, host layout, extension/capability
requirements, push-constant ranges, pipeline pairing, runtime resource
population, and visual parity require later implementation and runtime gates.

## Linear ownership and blocker graph

No Linear mutation is made by this written design. The tracker snapshot below
was verified via Linear MCP on 2026-07-12; live Linear remains authoritative.

| Parent | Child | Responsibility | Recorded state or blocker edge |
| --- | --- | --- | --- |
| `XRA-104` | `XRA-137` | Provisional HLSL-to-SPIR-V snapshot-scan design | Parent edge: `XRA-104` -> `XRA-137` |
| `XRA-137` | `XRA-138` | Toolchain | — |
| `XRA-137` | `XRA-139` | Manifest and jobs | — |
| `XRA-137` | `XRA-140` | Reflection | — |
| `XRA-137` | `XRA-141` | Cache, report, and heavy-runner design | — |
| `XRA-137` | `XRA-142` | Review/spec | — |
| `XRA-137` | `XRA-143` | Workflow guide | Done |
| `XRA-137` | `XRA-150` | Runner | Blocked by `XRA-142` |
| `XRA-137` | `XRA-146` | R3 pilot | Blocked by `XRA-150` |
| `XRA-137` | `XRA-148` | R3 full scan | Blocked by `XRA-146` |
| `XRA-137` | `XRA-144` | R2 admission | Blocked by `XRA-148` |
| `XRA-137` | `XRA-149` | R2 scan | Blocked by `XRA-144` |
| `XRA-137` | `XRA-147` | R1 admission | Blocked by `XRA-149` |
| `XRA-137` | `XRA-145` | R1 scan | Blocked by `XRA-147` |

Only the parent edge, `XRA-143` Done state, and listed native blocker edges are
asserted here; no other tracker state is inferred by this design.

## Execution inputs and exclusions

The runner accepts only a complete policy manifest, a complete official DXC
provenance/dependency closure, pinned SPIRV-Tools/SPIRV-Reflect/fact-parser
identities, and a reviewed lane-specific materialization manifest. Missing or
mismatched tools produce `preflight_tool_missing` or
`preflight_tool_mismatch`, abort the run before candidate attempts/jobs, and
are never silently substituted. Missing actual stage, entry point, ordered
macros, or requested/effective target produce the candidate-attempt outcomes
`stage_unresolved`, `entrypoint_unresolved`, `macro_profile_unfrozen`, or
`target_unfrozen`, respectively. An unapproved R2 or R1 lane produces
`phase_admission_failed` with the phase name and creates no jobs for that
phase. R2 and R1 retain separately reviewed compiler, entry-point, macro, and
resolver policies. Promotion above one worker requires the pilot's recorded
resource evidence. R5 descriptor mapping, host-layout ABI, normalized
descriptor access, push-constant limits, capability/extension policy, and
cross-stage pipeline pairing remain outside this static-fact lane.

This specification permits only static fact recording for frozen, fully
identified jobs. No scan, compiler invocation, archive operation, source edit,
build, Linear edit, or commit is performed by this design work.
