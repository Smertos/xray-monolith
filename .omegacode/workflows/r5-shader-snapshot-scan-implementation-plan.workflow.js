export const meta = {
  name: 'r5-shader-snapshot-scan-implementation-plan',
  description: 'Generate a reviewed implementation plan for the provisional HLSL to SPIR-V scanner',
  phases: [
    { title: 'Plan', detail: 'Independent implementation plans across architecture, tests, toolchain, and operations' },
    { title: 'Challenge', detail: 'Adversarial review of dependencies, correctness, and execution safety' },
    { title: 'Synthesize', detail: 'Produce one ordered implementation and validation plan' },
  ],
}

const PLAN = {
  type: 'object',
  additionalProperties: false,
  required: ['area', 'steps', 'files', 'tests', 'risks'],
  properties: {
    area: { type: 'string' },
    steps: { type: 'array', items: { type: 'string' } },
    files: { type: 'array', items: { type: 'string' } },
    tests: { type: 'array', items: { type: 'string' } },
    risks: { type: 'array', items: { type: 'string' } },
  },
}

const REVIEW = {
  type: 'object',
  additionalProperties: false,
  required: ['lens', 'blocking', 'nonblocking', 'requiredChanges'],
  properties: {
    lens: { type: 'string' },
    blocking: { type: 'array', items: { type: 'string' } },
    nonblocking: { type: 'array', items: { type: 'string' } },
    requiredChanges: { type: 'array', items: { type: 'string' } },
  },
}

const context = `
Repository: /extra/Projects/C++/xray-monolith
Approved design: docs/superpowers/specs/2026-07-12-provisional-hlsl-spirv-snapshot-scan-design.md
Design commit: 5f9bc30de
Linear parent: XRA-104 -> XRA-137
Implementation chain: XRA-150 runner -> XRA-146 R3 pilot -> XRA-148 full R3 -> XRA-144 R2 admission -> XRA-149 R2 scan -> XRA-147 R1 admission -> XRA-145 R1 scan/reconcile.

Constraints:
- Planning only. Read-only. Do not edit, install, download, build, compile shaders, unpack archives, mutate Linear, or run heavy commands.
- Preserve existing dirty NVTT/CMake work. Future implementation must use isolated OmegaCode worktrees and explicit file ownership.
- Use short-lived agents. Implementation first, production review, tests after proper implementation, test review, then validation.
- Every CMake configure command must include -DCMAKE_EXPORT_COMPILE_COMMANDS=1.
- All builds and shader compilation go through sole heavy_ops using tools/run-heavy, one command at a time, max two jobs/workers, initial shader pilot one worker.
- No game scripts/gamedata/archive mutation.
- Use the approved spec as authoritative. Identify ambiguities rather than silently changing it.
`;

phase('Plan')
const plans = (await parallel([
  () => agent(`${context}\nInspect repository conventions and propose the scanner module/CLI architecture, language choice, directory layout, schemas, interfaces, and tiny production commit sequence. Include exact likely files and dependency boundaries.`, { label: 'plan-architecture', effort: 'high', schema: PLAN, key: 'architecture-v1' }),
  () => agent(`${context}\nPlan deterministic toolchain acquisition/preflight, DXC API harness, include-trace prepass, compile/validate/reflect/fact-parse stages, and provenance manifests. Include exact failure handling and test doubles.`, { label: 'plan-toolchain', effort: 'high', schema: PLAN, key: 'toolchain-v1' }),
  () => agent(`${context}\nPlan tests after production implementation: unit/property/golden/fake-tool/integration tests, cache mutation/resume/snapshot-change tests, schema validation, and independent review gates. Include exact commands and fixtures without running them.`, { label: 'plan-tests', effort: 'high', schema: PLAN, key: 'tests-v1' }),
  () => agent(`${context}\nPlan operational execution and Linear transitions: isolated worktrees, commit ownership, heavy_ops pilot/resource gate, R3 full pass, R2/R1 admission and scans, artifact/report review, failure recovery, and compact user progress reporting.`, { label: 'plan-operations', effort: 'high', schema: PLAN, key: 'operations-v1' }),
])).filter(Boolean)

phase('Challenge')
const planText = JSON.stringify(plans, null, 2)
const reviews = (await parallel([
  () => agent(`${context}\nAdversarially review these plans for technical correctness and whether they implement every approved identity, sealing, outcome, reflection, cache, and schema invariant.\n${planText}`, { label: 'review-correctness', effort: 'high', schema: REVIEW, key: 'review-correctness-v1' }),
  () => agent(`${context}\nAdversarially review these plans for repo integration hazards, dirty-worktree collisions, portability, dependency/provenance mistakes, and inadequate test seams.\n${planText}`, { label: 'review-integration', effort: 'high', schema: REVIEW, key: 'review-integration-v1' }),
  () => agent(`${context}\nAdversarially review these plans for orchestration/resource safety, missing Linear ownership, incorrect phase ordering, unverifiable completion claims, and absent recovery paths.\n${planText}`, { label: 'review-operations', effort: 'high', schema: REVIEW, key: 'review-operations-v1' }),
])).filter(Boolean)

phase('Synthesize')
const result = await agent(`${context}
Produce one implementation-ready plan from the proposals and adversarial reviews.

Required output:
- State the chosen architecture/language and why it matches repo conventions.
- Map every implementation step to an existing Linear issue and explicit file ownership.
- Use tiny ordered commits; identify blockers and parallel-safe work.
- Production implementation must precede test writing, then independent production review, test writing, test review, native/light validation, and serialized heavy validation.
- Give exact commands where knowable; every CMake configure includes -DCMAKE_EXPORT_COMPILE_COMMANDS=1.
- Separate lightweight commands from heavy_ops-only commands.
- Include isolated worktree/merge strategy that preserves current dirty NVTT changes.
- Include toolchain download/provenance approval, fake-tool validation, one-job real preflight, R3 one-worker pilot, measured promotion to at most two, full R3, then R2 and R1.
- Define evidence required to move Linear statuses through Ready to Implement, In Progress, Validation, In Review, Done.
- Do not implement or claim any scan has run.
- List unresolved implementation decisions that must be answered before the corresponding step.

Plans:
${planText}

Reviews:
${JSON.stringify(reviews, null, 2)}`, { label: 'implementation-plan-synthesis', effort: 'xhigh', key: 'synthesis-v1' })

return result
