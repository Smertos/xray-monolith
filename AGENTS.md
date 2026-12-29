# Xray-Monolith

This project is a fork of game engine Xray that powers legendary game series
"S.T.A.L.K.E.R.". This fork has seen its fair share of modernization, and the
effort continues.

## Current Renderer Goal

Our current major renderer goal is to port, rewrite, or prune every R4 (DX11)
shader family for R5 (Vulkan) with full feature parity. If asked to continue
shader porting or rewriting, use the
[R4 to R5 Shader Porting Roadmap](docs/rendering/r5-shader-porting-roadmap.md)
as the authoritative progress ledger and update its status and evidence as the
work changes.

## Guidelines

* Plan work in proportion to its scope, uncertainty, and risk. Before
  implementation, state the objective, expected outcome, final artifact, and
  stop condition. Decompose work only when it contains independently
  deliverable or dependency-separated parts.
* When asking the user to review a plan or specification, use
  `$plannotator-last`: make the plan or specification the latest rendered
  assistant response, open it in Plannotator on the next turn, and incorporate
  the returned annotations. Do not substitute a plain-text approval prompt
  when Plannotator is available.
* Serialize builds, `.db*` unpack/pack/rewrite operations, bulk shader-corpus
  compilation, and equivalent sustained CPU/RAM work through
  `tools/run-heavy -- COMMAND`. Run only one such operation at a time. Builds
  use at most four compiler jobs. Archive and bulk-shader tools use at most two
  workers and default to one until their peak memory is bounded.
* Before starting a new build, close any test game launched for an earlier
  iteration. Never terminate a game the user may be actively using without
  confirmation.
* Do not add admission classes, a Git-common-dir flock, an inspection-command
  registry, nested lease state, a contention exit status of 75, bypass
  detection, or repository scheduler machinery for the heavy-operation policy.
* Default to the smallest standard-library script or existing tool, and require explicit user approval before adding dependencies, vendoring libraries, or building reusable infrastructure. For scripting use Bun or Python. Do not use C++ for scripting.
* Every completed artifact needs validation proportional to its type and risk:
  tests, builds, or static checks for code; logs, screenshots, or an
  owner-requested runtime smoke for runtime behavior; and source-backed
  consistency checks for documentation or research. If validation cannot be
  performed, report the limitation explicitly.
* Testing a native build for the host platform is preferred.
* Windows builds support only Windows 10 x64 and Windows 11 x64: no Windows on
  Arm, no 32-bit, and Windows Server is not a target. A Windows build counts as
  verified only after it has run on real Windows 10 and Windows 11 x64. See
  [Supported Windows Platforms](TESTING.md#supported-windows-platforms).
* For crash or bug diagnosis, use debugger evidence when practical. If Wine or
    debugger limitations make that insufficient, add temporary instrumentation
    to engine source, build a new exe, test with that instrumentation, and remove
    the temporary instrumentation after the issue is fixed.
* To find what makes the running game slow, record it with Tracy from the command
  line. See [Profile a running game with Tracy](docs/profiling.md).
* When the owner reports a problem in the running game, ask for a capture (F10) or
  look for one in `appdata/captures`. See [Capture a frame](docs/frame-capture.md).

## Scope Control

Before implementation, classify the work as a bounded investigation, one-off
automation, or an explicitly mandated production feature. State the original
question or objective, expected outcome, final artifact, and stop condition. A
bounded task defaults to at most one primary artifact and at most one disposable
script. Exceeding either limit requires explicit user approval.

For bounded work, use an existing tool or the smallest standard-library Bun or
Python script that can answer the question. Dependencies, vendoring, C++
scripting, reusable tools, and production infrastructure require explicit user
approval. Produce real evidence before designing infrastructure. Record
nonessential ambiguity as a limitation rather than turning it into more work.

If the work expands beyond the stated artifact, stop condition, one script, or
approved task decomposition, stop and request re-scoping approval. Prior effort
is sunk cost and never justifies continuing work that no longer serves the
original objective. Scope-expanding recommendations must be rejected. An
explicit production mandate relaxes only the limits necessary for that product
work; it does not authorize adjacent frameworks or infrastructure.

## Progressive Fidelity

Use progressive fidelity for uncertain, experimental, or end-to-end work.
Passes may be combined or skipped for bounded deterministic work when existing
evidence is sufficient. When the workflow applies, work breadth-first through
observable passes:

1. **Sketch:** prove the end-to-end path with the roughest useful attempt.
2. **Block-in:** exercise the complete path with representative real inputs.
3. **Refine:** address only failures and uncertainty demonstrated by evidence
   from the prior pass.
4. **Finish:** add robustness, tests, reusable interfaces, and optimization only
   when productionization has been explicitly approved.

Each pass must leave reviewable evidence such as command output, a report, a
screenshot, or a running slice. Do not build foundations for later passes or
polish internal architecture before the current pass shows they are needed.
Prototypes are disposable; replacing one after it answers its question is a
successful outcome.

Keep discoveries within the current task unless they are independently
deliverable and explicit scope expansion has been approved. After a handoff,
context compaction, resumption, or scope change, restore and restate the
original question or objective, final artifact, current layer, evidence, stop
condition, and remaining work strictly necessary to meet it. Ordinary pass
updates need only record evidence and remaining work. Never promote the newest
detail into the top-level objective. Stop when the original question or
acceptance condition is answered.

## Anomaly Test Environment

* Agents must not launch the game on the owner's machine, not even hidden,
  muted, or under a debugger, unless the owner asks for that specific run.
  Otherwise, report runtime checks as not run.
* `~/.local/share/xray-shared/Anomaly/` is the canonical Anomaly source and is
  strictly read-only.
* Unpacked R4 shaders are in
  `~/.local/share/xray-shared/unpacked-anomaly-shaders/` and captures are in
  `~/.local/share/xray-shared/captures/`.
* Create at most one disposable repository-local copy at
  `_build/runtime/anomaly-smoke/`. The `_build/` tree is Git-ignored. All
  experiments and owner-requested launches must use this copy; never launch
  modified binaries from or write outputs into the canonical source.
* For engine-only iteration, copy newly built `.exe` files only into
  `_build/runtime/anomaly-smoke/bin/`.
* When repository `gamedata/` changes must be tested, rebuild
  `00_modded_exes_gamedata.db0` and replace only
  `_build/runtime/anomaly-smoke/db/mods/00_modded_exes_gamedata.db0`. Do not
  modify loose game scripts or loose `gamedata` in either the canonical source
  or smoke copy. Do not replace any other archive.
