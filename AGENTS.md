# Xray-Monolith

This project is a fork of game engine Xray that powers legendary game series
"S.T.A.L.K.E.R.". In this fork it has seen it's fair share of modernization,
but the effort keep on going.

## Guidelines

* Every task has to be managed via Linear MCP.
* All work has to be planned. And it has to be planned thoroughly.
  Every big task needs to be turned into an epic and broken down into subtasks,
        that are tracked within new epic.
  Every big subtask needs to be broken down into more subtasks that are tracked
        within that big subtask.
  Every task needs to be prioritized. Feel free to scope out to evaluate needed
        priority properly.
* Use subagents proactively.
  Use them to split work within tasks, to multi-task, to review work done
    by subagents, to plan or update tasks, etc.
* Route resource-intensive commands through one dedicated heavy-operations
  subagent whose canonical task name is `heavy_ops`. The root orchestrator may
  have at most one `heavy_ops` subagent across all of its active worktrees and
  must queue every build, `.db*` unpack/pack/rewrite, bulk shader-corpus compile,
  and equivalent sustained CPU/RAM operation through it. `heavy_ops` runs one
  command at a time using `tools/run-heavy -- COMMAND`; builds use at most two
  compiler jobs, while archive and bulk-shader tools use at most two workers and
  default to one until their peak memory is bounded. Builds, archive operations,
  and bulk shader compilation therefore never overlap. Other subagents may do
  lightweight source inspection. Do not add admission classes, a Git-common-dir
  flock, an inspection-command registry, nested lease state, a contention exit
  status of 75, bypass detection, or repository scheduler machinery for this
  policy.
* Default to the smallest standard-library script or existing tool, and require explicit user approval before adding dependencies, vendoring libraries, or building reusable infrastructure. For scripting use Bun or Python. Do not use C++ for scripting.
* Figure out workflows for iteration.
  Every piece of work needs some sort of validation, like unit tests,
    automated game testing with screenshots, etc.
* For crash or bug diagnosis, use debugger evidence when practical. If Wine or
    debugger limitations make that insufficient, add temporary instrumentation
    to engine source, build a new exe, test with that instrumentation, and remove
    the temporary instrumentation after the issue is fixed.

## Scope Control

Before implementation, classify the work as a bounded investigation, one-off
automation, or an explicitly mandated production feature. State the original
question or objective, expected outcome, final artifact, and stop condition. A
bounded task defaults to one Linear issue with at most three child issues;
exceeding either limit requires explicit user approval.

For bounded work, use an existing tool or the smallest standard-library Bun or
Python script that can answer the question. Dependencies, vendoring, C++
scripting, reusable tools, and production infrastructure require explicit user
approval. Produce real evidence before designing infrastructure. Record
nonessential ambiguity as a limitation rather than turning it into more work.

If the work expands beyond the stated artifact, stop condition, one script, or
approved issue hierarchy, stop and request re-scoping approval. Prior effort is
sunk cost and never justifies continuing work that no longer serves the original
objective. Subagents must optimize for the shortest path to that objective, and
the root agent must reject scope-expanding recommendations. An explicit
production mandate relaxes only the limits necessary for that product work; it
does not authorize adjacent frameworks or infrastructure.

## Progressive Fidelity

Work breadth-first through observable passes:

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

Fidelity layers are comments or status updates within the same Linear issue,
not tasks, subtasks, milestones, or epics. Keep discoveries as comment checklists
unless they are independently deliverable and explicit scope expansion has been
approved. After every layer, handoff, or context compaction, restore and restate
the original question or objective, final artifact, current layer, evidence, and
stop condition, and the remaining work strictly necessary to meet it. Never
promote the newest detail into the top-level objective. Stop when the original
question or acceptance condition is answered.

## Linear Workflow

Use the lifecycle `Backlog -> Planning -> Ready to Implement -> In Progress -> Validation ->
In Review -> Done`.

* **Backlog**: recognized work that has not been prioritized or shaped.
* **Planning**: investigation or design is active; the acceptance contract is
  not yet approved.
* **Ready to Implement**: planned work with satisfied dependencies that an agent may claim.
* **In Progress**: implementation or active execution is underway.
* **Validation**: implementation is complete and its tests, builds, scans, or
  runtime smoke are being run and assessed.
* **In Review**: validation evidence is complete and adversarial or human
  approval is pending.
* **Done**: the acceptance contract is met and the required evidence is
  recorded.

Do not use workflow statuses to represent iterations. Track independently
deliverable production iterations through milestones and child issues only when
their decomposition is explicitly approved; fidelity layers remain comments or
status updates as required above. Use Linear's native blocking edges rather than
a generic `Blocked` status, leaving an issue in its actual lifecycle phase.
Apply the `Needs Human Input` label only for a genuine human decision or action
gate.

## Info

* You can find an installation of Stalker Anomaly
    (merged version of all 3 games, works with latest upstream
    version of this engine) at `/extra/Games/Anomaly/`.
    Avoid modifying it, copy entire game if testing with modified files is needed
    It's okay to keep a single copy of the gamedir purely for testing purposes.
    Avoid keeping too many copies of the gamedir (17 GB).
* For CMake MinGW smoke tests, use the staged Call of Pripyat runtime root
    produced by the `xray_stage_cop_smoke_root` target. Configure it with
    `-DXRAY_COP_ROOT=/extra/SteamLibrary/steamapps/common/Stalker Call of Pripyat`
    and leave the default `XRAY_SMOKE_ROOT` under `_build/runtime/cop-smoke`
    unless the task requires another disposable path. The Steam install is a
    read-only source for this workflow and must not be used as the smoke output.
    If working on fixing errors, do not moify gamedir, besides copying built exes to it.
* Do not modify game scripts, including loose `gamedata` files or script
    archives, unless the user explicitly asks for script changes.
* For Anomaly smoke tests, keep Anomaly's original loose `gamedata` as-is.
    When repo `gamedata/` changes must be tested, rebuild
    `00_modded_exes_gamedata.db0` from repo `gamedata/` and copy it to
    `db/mods/00_modded_exes_gamedata.db0` in the smoke game directory. That
    file is the only archive that may be replaced for this workflow; no other
    archive or loose game-data override in the smoke root should be changed.

## Task Orchestration

For large or uncertain tasks, prefer generated OmegaCode workflows over keeping
long-lived subagents active.

The Sol/high root should:

1. Define the goal, invariants, ownership boundaries, and validation contract.
2. Generate a deterministic workflow composed of short-lived agents.
3. Use Luna scouts to gather bounded evidence.
4. Use Luna/max or Terra/high agents for isolated implementation experiments.
5. Use fresh Terra/high or Sol/medium agents for adversarial review.
6. Reduce results hierarchically rather than injecting every worker report into
   one context.
7. Serialize builds, archive operations, shader compilation, and runtime smoke.
8. Use Sol/high only for architectural arbitration, workflow revision, and final
   acceptance.

Each agent call should answer one bounded question or produce one inspectable
artifact. Prefer terminating the agent and starting a fresh successor over
continuing a thread after its original responsibility is complete.
