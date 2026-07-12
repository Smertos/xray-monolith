# XRA-137 Provisional HLSL-to-SPIR-V Snapshot Scan: Implementation Plan

Status: implementation planning complete; no implementation, tool invocation,
build, scan, archive operation, Linear mutation, or commit is performed by
this plan.

Date: 2026-07-12

Approved design: `5f9bc30de094c22c71a4893fbac24ea86597883e`,
[`2026-07-12-provisional-hlsl-spirv-snapshot-scan-design.md`](../specs/2026-07-12-provisional-hlsl-spirv-snapshot-scan-design.md).

Planning provenance: OmegaCode run `wf_8eb7ee6cffec` at
`~/.omegacode/runs/wf_8eb7ee6cffec/result.json`.

## Scope, invariants, and architecture

Implement the approved static-fact lane as a standalone, host-native C++17
leaf project in `tools/xra137`. It has three isolated targets: the scanner
coordinator, the pinned `IDxcCompiler3` / `IDxcIncludeHandler` harness, and
its tests. It does not link engine, renderer, VFS, NVTT, archive, or game-data
code, and it does not integrate with root CMake. This avoids configuring the
active checkout's unrelated dirty NVTT/CMake/solution work while retaining
CMake/C++17 conventions.

The coordinator's only allowed data flow is the design's sealed snapshot →
discovery → materialization/attempt → fresh R3 trace → job/cache → DXC →
`spirv-val` → reflection/facts → run-private artifacts → final rehash →
publication. It records static facts only; no output, status, or report may
state or imply R5 compatibility, runtime coverage, R5 layout acceptance, or
runtime rendering correctness.

The canonical snapshot, game installation, scripts, `gamedata`, archives, and
the dirty root worktree stay read-only. Scanner-owned writes are confined to
the clean worktree's `_build/xra137/**`, except the existing `tools/run-heavy`
bookkeeping permitted by the approved design.

## Isolation, worktree, and commit discipline

Before implementation, an authorized owner creates a clean detached worktree
from the approved design commit; this command is planned, not run:

```sh
git -C /extra/Projects/C++/xray-monolith worktree add --detach \
  /extra/Projects/C++/xray-monolith-xra137-int \
  5f9bc30de094c22c71a4893fbac24ea86597883e
```

All production, test, review, and execution work happens in short-lived
OmegaCode worktrees rooted in that clean integration tree. The active checkout
is never configured, cleaned, reset, merged into, or used as a scan root.
An authorized integration owner cherry-picks only accepted, tiny commits into
the clean integration line after their independent review. This preserves the
existing changes under `src/3rd party/NVTT/**`, `src/CMakeLists.txt`, and
`src/engine*.sln` without staging, deriving inputs from, or modifying them.

Parallel work is limited to read-only evidence collection and review of a
frozen commit. Production edits, test edits, builds, real-tool preflight,
publication, and lane scans are serialized by the issue gates below.

## Linear map and lifecycle evidence

The verified tracker snapshot used during planning reports `XRA-142` In
Progress and blocking `XRA-150`; `XRA-138` through `XRA-141` are Done accepted
inputs rather than additional blockers. The tracker remains authoritative.
After this plan's commit and validation, `XRA-142` is intended to close and
`XRA-150` and `XRA-151` are intended to become Ready to Implement; that
transition has not yet been recorded. The approved design status is now
recorded in the specification, but an authorized tracker owner must record the
corresponding lifecycle transition and unblock edge before implementation
starts.

| Order | Issue | Responsibility and ownership | Native dependency / completion evidence |
| --- | --- | --- | --- |
| 0 | `XRA-142` | Written design and this plan | This plan's commit and validation are intended to close `XRA-142`, clearing its edges to `XRA-150` and `XRA-151`; that closure is not yet recorded. |
| 1 | `XRA-150` | Runner parent; owns `tools/xra137/**` | Blocked by `XRA-142` until the planned closure; then Ready to Implement as the parent for production, reviews, tests, and validation children. |
| 1a | `XRA-151` | Production core: `tools/xra137/{CMakeLists.txt,include/**,src/**,schemas/**}` | Blocked by `XRA-142` until the planned closure; then Ready to Implement, with five reviewed production commits frozen for `XRA-152`. |
| 1b | `XRA-152` | Independent production review | Reviews `XRA-151` against all approved sealing, identity, trace, outcome, cache, publication, and non-compatibility invariants. |
| 1c | `XRA-153` | Tests: `tools/xra137/tests/{unit,fixtures,fakes}/**` | Starts only after `XRA-152` accepts the frozen production commit. |
| 1d | `XRA-154` | Independent test review | Reviews `XRA-153` for deterministic coverage, valid seams, and no real shader compilation in unit tests. |
| 1e | `XRA-155` | Light validation and one-job real preflight evidence | Starts after `XRA-154`; owns build/test evidence and the reviewed one-job preflight record only under `_build/xra137/**`. |
| 2 | `XRA-146` | R3 pilot: `tools/xra137/admission/r3/**`, `tools/xra137/materializations/r3-pilot/**` | Follows completed `XRA-150`; one-worker pilot, resource envelope, interruption/resume, and final rehash evidence. |
| 3 | `XRA-148` | R3 full scan: `tools/xra137/materializations/r3/**` | Follows `XRA-146`; every selected R3 attempt has one final outcome and report denominators reconcile. |
| 4 | `XRA-144` | R2 admission: `tools/xra137/admission/r2/**` | Follows `XRA-148`; separately reviewed R2 policy and materialization authority, or a no-job `phase_admission_failed` record. |
| 5 | `XRA-149` | R2 scan parent | Blocked by `XRA-157`; owns the R2 execution chain after `XRA-144`. |
| 5a | `XRA-156` | R2 pilot: `tools/xra137/materializations/r2-pilot/**` | One-worker, separately reviewed R2 pilot evidence. |
| 5b | `XRA-157` | R2 full scan: `tools/xra137/materializations/r2/**` | Final rehash and R2 denominator reconciliation; completion unblocks `XRA-149`. |
| 6 | `XRA-147` | R1 admission: `tools/xra137/admission/r1/**` | Blocked by existing `XRA-149` edge; follows R2 full scan, with separately reviewed R1 policy and materialization authority, or a no-job `phase_admission_failed` record. |
| 7 | `XRA-145` | R1 scan parent and provisional aggregate | Blocked by `XRA-159`; owns the R1 execution/reconciliation chain after `XRA-147`. |
| 7a | `XRA-158` | R1 pilot: `tools/xra137/materializations/r1-pilot/**` | One-worker, separately reviewed R1 pilot evidence. |
| 7b | `XRA-159` | R1 full scan/reconciliation: `tools/xra137/materializations/r1/**` | Final rehash plus distinct R3/R2/R1 provisional report reconciliation; completion unblocks `XRA-145`. |

Each issue moves through the repository lifecycle with evidence, not merely
elapsed work:

| Status | Required recorded evidence |
| --- | --- |
| Ready to Implement | Prior native blocker is Done; the clean worktree and owner/path boundary are recorded; all gate decisions required for that issue are approved. |
| In Progress | Owner, worktree path and commit, child gate, and exclusive write paths are recorded. |
| Validation | Required independent review is accepted; deterministic evidence is complete; any heavy preflight, pilot, or scan evidence is being assessed. |
| In Review | Required artifact hashes/schema checks, final rehash where applicable, denominator reconciliation, resource evidence, and independent review are complete. |
| Done | Acceptance evidence, immutable evidence paths, commit/run IDs, and the unblocked next native edge are recorded. |

## XRA-150 production commits (`XRA-151`)

Production code is written before tests. Each commit stays within the ownership
row above and is reviewed as a frozen unit; no root `CMakeLists.txt`,
`src/**`, solution, script, archive, or snapshot change is permitted.

1. `xra137: add isolated C++17 scanner shell`
   - Add the leaf `tools/xra137/CMakeLists.txt`, target boundary, C++17 guard,
     output-root guard, and minimal coordinator/harness entry boundaries.
   - Define no unapproved scanner command-line grammar.

2. `xra137: add canonical identities and sealed snapshot`
   - Add typed models plus RFC 8785 JCS, UTF-8 SHA-256, schema-id/path
     registry, and all native/`null`/`{ "state": "unknown" }` identity
     encodings required by the design.
   - Add regular-file-only sealing, ASCII and case-collision rejection,
     bytewise tree digest, per-read length/hash verification, and final-tree
     rehash.

3. `xra137: add discovery, materialization, and R3 trace`
   - Add stage/header/recipe discovery; materialization and attempt records;
     the exact two-probe R3 resolver; and the fresh trace artifacts/identity.
   - Preserve the rule that materialization/trace failure creates an attempt
     but neither a cache lookup nor a job/result identity.

4. `xra137: add approved-toolchain adapters`
   - Add the provenance preflight and the pinned DXC harness for preprocess
     and compilation, plus `spirv-val`, SPIRV-Reflect, and SPIRV-Tools fact
     adapters.
   - Retain only raw structural reflection, ordered capabilities/extensions,
     and raw access decorations; add no normalized descriptor-access or R5
     compatibility judgment.

5. `xra137: add coordinator, immutable artifacts, and reports`
   - Add final-outcome/checkpoint/cache-event precedence, scratch-to-hashed,
     schema-validated, synced, atomic run-private publication, and one
     run-local index record.
   - Require fresh trace before every cache lookup; reject incomplete,
     corrupt, or conflicting cache entries into same-run fresh execution; and
     promote shared cache/report only after the final whole-tree rehash.

`XRA-152` then performs a fresh production review of commit 5 and all five
commits together. It must verify candidate/attempt/job/result separation,
failure precedence, no publication after cancelled/interrupted/mutated runs,
and exact static-fact language. Its accepted evidence is the sole admission to
`XRA-153`.

## Tests, reviews, and light validation

`XRA-153` adds tests only after `XRA-152` acceptance. Test doubles sit behind
the production adapters for sealed-filesystem mutation, DXC API/preprocess
callbacks and diagnostics, validator/reflection/fact-parser results, cache
corruption/publication failure, and cancellation checkpoints. Static SPIR-V
fixtures and synthetic snapshots supply all unit inputs; no unit or fake-tool
test compiles a shader.

The test suite must cover:

- bytewise sealing order, non-ASCII paths, case collision, every-read mutation,
  and final-rehash mutation;
- exact R3 first probe/fallback, case-sensitive misses, backslash mapping,
  invalid/absolute/root-escape literals, missing includes, and cycles;
- materialization schema/precedence, candidate-attempt/job accounting, and
  identity invalidation for policy, toolchain, resolver, macros, source, and
  include closure;
- DXC/validator/reflector/fact-parser failure, empty module, malformed schema,
  and `static_facts_recorded` outcomes;
- complete artifact hashing, atomic publication, mandatory re-trace on cache
  hit, incomplete/corrupt/conflicting cache rejection, source-cache
  immutability, exactly one consuming-run index record, and no publication on
  cancellation, interruption, or snapshot mutation.

`XRA-154` is a new independent test review. It confirms the fixtures are
hermetic, doubles exercise production interfaces rather than copied logic,
and no test accidentally invents a production CLI contract.

The following lightweight commands are planned for the clean worktree. Every
CMake configure includes the required compilation-database export:

```sh
git -C /extra/Projects/C++/xray-monolith-xra137-int status --short

cmake -S tools/xra137 -B _build/xra137/tool-build -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=1

ctest --test-dir _build/xra137/tool-build --output-on-failure
```

The build required before `ctest` is a heavy operation and therefore is queued
through the root's sole `heavy_ops` agent, one command at a time. This planned
command caps compiler jobs at two:

```sh
tools/run-heavy -- cmake --build _build/xra137/tool-build --parallel 2
```

`XRA-155` accepts the configure, build, deterministic test, and review
evidence before any real tool is admitted. The scanner CLI is deliberately
unsettled, so this plan names no scanner invocation arguments. Once the CLI
grammar and real preflight input are approved, `heavy_ops` runs that exact
approved command through `tools/run-heavy --` with one scanner worker. Its
evidence records the toolchain manifest/provenance closure, outcome,
run-private diagnostics, and absence of shared publication before the pilot.

## Heavy execution and lane sequence

All builds, real preflight, pilot runs, full scans, archive operations, and
bulk shader compilation are serialized through the root's one `heavy_ops`
agent using `tools/run-heavy --`. The initial scanner worker count is exactly
one. No scan overlaps a build, archive operation, or another bulk shader task.

1. `XRA-155` performs the approved one-job real preflight only after fake/static
   validation and toolchain approval. Tool absence/mismatch ends it before
   candidate attempts/jobs; no substitute frontend is allowed.
2. `XRA-146` runs only reviewed, evidence-backed R3 pilot materializations.
   It records CPU, peak memory, wall time, temporary/retained disk, output
   rate, and interruption/resume behavior without snapshot mutation.
3. A review explicitly authorizes at most two scanner workers from the pilot
   resource evidence. Without that approval, later work remains at one worker.
4. `XRA-148` processes each selected R3 attempt to exactly one final outcome,
   performs a fresh trace before every cache lookup, rehashes the complete
   snapshot before publication, and reconciles its distinct denominators.
5. `XRA-144` establishes independently reviewed R2 admission inputs. `XRA-156`
   runs the one-worker R2 pilot and `XRA-157` performs its full scan. R2 does
   not inherit any R3 resolver, compiler, entrypoint, macro, target, or
   materialization policy.
6. `XRA-147` establishes independently reviewed R1 admission inputs. `XRA-158`
   runs the one-worker R1 pilot and `XRA-159` performs the R1 full scan and
   final provisional reconciliation. R1 likewise inherits no R3 or R2 policy.

A failed trace creates no job/cache lookup. A cache rejection forces fresh work
in the same run. A cancellation, interruption, snapshot mutation, or failed
final rehash leaves only private diagnostics and performs no cache/report
publication; a later attempt uses a new run ID.

## Approval gates before the affected work

These are explicit pre-step gates, not implementation assumptions:

| Before | Required decision and recorded evidence |
| --- | --- |
| `XRA-151` toolchain-adapter commit | Approve host/ABI; official Microsoft DXC release URL, tag, asset, SHA-256, license/provenance; acquisition location; complete loaded-dependency enumeration; SPIRV-Tools/SPIRV-Reflect versions; and licensed JCS/JSON/SHA implementation. |
| `XRA-151` identity/persistence completion | Approve the aggregate policy/toolchain/materialization manifest authority and field contract; symlink policy; trace-identity projection; failed-result artifact/cacheability rule; cache-conflict transaction; cancellation checkpoints; and interrupted-run recovery record. |
| `XRA-155` real preflight | Approve the scanner CLI grammar, run-ID derivation, exact reviewed preflight input, and provenance manifest for the selected real tool closure. |
| `XRA-146` and `XRA-148` | Approve R3 materialization evidence format, materialization reviewer, pilot selection rule, resource-envelope acceptance rule, and worker-promotion threshold. |
| `XRA-144` and `XRA-147` | Approve separate lane-specific resolver evidence, compiler API/target, entrypoint evidence, macro policy, source/materialization authority, and pilot policy for R2 or R1 respectively. |

No gate authorizes source, script, archive, snapshot, game-installation, root
CMake, engine, NVTT, solution, Linear, or commit changes outside its recorded
owner and approved worktree.
