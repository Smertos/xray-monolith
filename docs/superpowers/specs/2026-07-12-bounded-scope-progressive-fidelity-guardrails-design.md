# Bounded Scope and Progressive Fidelity Guardrails

**Linear issue:** XRA-176  
**Status:** Approved

## Purpose

Planning must constrain work rather than manufacture it. These guardrails keep
bounded questions bounded and make early evidence more valuable than speculative
infrastructure.

## Scope Control

Before implementation, state the original objective, expected artifact, and stop
condition. A bounded task defaults to one Linear issue with at most three child
issues. Child issues are permitted only for independently deliverable work and
require explicit approval when they expand the original scope.

Use an existing tool or the smallest standard-library Bun or Python script that
can answer the question. Dependencies, vendoring, C++ scripting, reusable tools,
and production infrastructure require explicit user approval. Produce real
evidence before designing infrastructure.

If the work grows beyond one script or three children, stop and request
re-scoping approval. Record nonessential ambiguity as a limitation instead of
turning it into more work. Prior effort is sunk cost and never justifies
continuing work that no longer serves the original objective.

An explicit production mandate relaxes only the limits necessary for that
product work. It does not authorize adjacent frameworks or infrastructure.

## Progressive Fidelity

Work breadth-first through observable passes:

1. **Sketch:** prove the end-to-end path with the roughest useful attempt.
2. **Block-in:** exercise the complete path with representative real inputs.
3. **Refine:** address failures and uncertainty demonstrated by the prior pass.
4. **Finish:** add robustness, tests, reusable interfaces, and optimization only
   when productionization has been explicitly approved.

Each pass must leave reviewable evidence such as command output, a report, a
screenshot, or a running slice. Do not build foundations for later passes before
the current pass shows they are needed. Stop when the original question or
acceptance condition is answered.

Fidelity layers are progress updates, not work items. Record the current layer,
evidence, findings, and next refinement in comments on the same Linear issue.
Never create tasks, subtasks, milestones, or epics merely to represent fidelity
layers or the details discovered within them.

## Detail-Level Invariant

The original objective remains the top-level frame throughout the task. A detail
investigated during one layer must not become a new top-level objective merely
because it is the current focus.

Every handoff or compacted-context summary must restore:

- the original objective and expected artifact;
- the current fidelity layer and evidence already obtained;
- the original stop condition; and
- the remaining work strictly necessary to meet it.

Agents must evaluate proposed detail work against that restored frame. If a
detail is not necessary to answer the original question, record it as a finding
or limitation and stop pursuing it. Further decomposition requires explicit
scope-expansion approval.

## Non-Goals

These guardrails add no templates, checklists, workflow engine, reporting system,
or other process subsystem. They are concise decision rules for `AGENTS.md`.
