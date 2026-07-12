export const meta = {
  name: 'r5-shader-snapshot-scan-design',
  description: 'Design a provisional snapshot-wide HLSL to SPIR-V compatibility scan',
  phases: [
    { title: 'Design', detail: 'Independent designs for toolchain, reflection, job discovery, and reproducibility' },
    { title: 'Critique', detail: 'Adversarial review for correctness, coverage honesty, and operability' },
    { title: 'Synthesize', detail: 'Produce one implementation-ready design recommendation' },
  ],
}

const PROPOSAL = {
  type: 'object',
  additionalProperties: false,
  required: ['area', 'recommendation', 'decisions', 'risks', 'evidence'],
  properties: {
    area: { type: 'string' },
    recommendation: { type: 'string' },
    decisions: { type: 'array', items: { type: 'string' } },
    risks: { type: 'array', items: { type: 'string' } },
    evidence: { type: 'array', items: { type: 'string' } },
  },
}

const CRITIQUE = {
  type: 'object',
  additionalProperties: false,
  required: ['lens', 'mustFix', 'shouldFix', 'accepted'],
  properties: {
    lens: { type: 'string' },
    mustFix: { type: 'array', items: { type: 'string' } },
    shouldFix: { type: 'array', items: { type: 'string' } },
    accepted: { type: 'array', items: { type: 'string' } },
  },
}

const context = `
Repository: /extra/Projects/C++/xray-monolith
Linear task: XRA-137
Approved scope: provisional scan of the existing pre-unpacked Anomaly shader snapshot. R3 first, then R2/R1. No archive unpacking. Every output is provisional and must not claim overlay winners, runtime permutation coverage, R4 parity, or zero-gap coverage.
Acceptance per concrete compile job: pinned DXC emits Vulkan SPIR-V; spirv-val accepts it; reflection captures descriptor/resource bindings, constant-buffer layout, stage inputs/outputs, and push constants against an explicit policy.
Known facts: dxc is absent locally; glslangValidator 16.2 and SPIRV-Tools 2026.1 exist. Snapshot is _build/runtime/unpacked-anomaly-shaders/shaders with 948 files, including 449 under r3. Extensions include .ps/.vs/.gs/.hs/.ds/.cs, .h includes, and Lua .s recipes. R4 compiles HLSL through D3DCompile with a custom include handler, many runtime defines, entry main, and r3\\ namespace. Tracked loose shaders lack the full include closure. Worktree has unrelated in-progress NVTT/squish changes; do not propose touching them.
Constraints: design/research only; read-only; no build, shader compilation, archive operation, source edit, or Linear mutation. Use local evidence and official primary documentation only. Keep future bulk compilation serialized through tools/run-heavy with at most two workers and R3 before R2/R1.
`;

phase('Design')
const proposals = (await parallel([
  () => agent(`${context}\nDesign the pinned DXC + SPIR-V Tools acquisition/version/command contract. Cover Vulkan target environment, stage profiles, flags, include handling, deterministic hashes, and official-source provenance.`, { label: 'toolchain-contract', effort: 'high', schema: PROPOSAL, key: 'toolchain-v1' }),
  () => agent(`${context}\nDesign reflection and layout validation. Compare suitable reflection mechanisms, define the JSON evidence schema and what can be validated before an R5 descriptor-layout implementation exists. Separate structural facts from policy failures.`, { label: 'reflection-layout', effort: 'high', schema: PROPOSAL, key: 'reflection-v1' }),
  () => agent(`${context}\nDesign snapshot job discovery. Derive stage, entrypoint, include closure, shader recipe associations, define profiles, and failure taxonomy without pretending every source file is a valid standalone job. Explain R3-first then R2/R1 scheduling.`, { label: 'job-discovery', effort: 'high', schema: PROPOSAL, key: 'jobs-v1' }),
  () => agent(`${context}\nDesign reproducible artifacts, cache keys, manifests, reports, resume behavior, resource bounds, and validation workflow. Ensure results can later be reconciled with authoritative ResourceStore/VFS winners and canonical R4 requests.`, { label: 'evidence-and-operations', effort: 'high', schema: PROPOSAL, key: 'evidence-v1' }),
])).filter(Boolean)

phase('Critique')
const proposalText = JSON.stringify(proposals, null, 2)
const critiques = (await parallel([
  () => agent(`${context}\nAdversarially review these proposals for HLSL/DXC/SPIR-V technical correctness. Refute unsupported assumptions.\n${proposalText}`, { label: 'critic-correctness', effort: 'high', schema: CRITIQUE, key: 'critic-correctness-v1' }),
  () => agent(`${context}\nAdversarially review these proposals for false coverage claims, denominator ambiguity, entrypoint/permutation mistakes, and inability to reconcile provisional results later.\n${proposalText}`, { label: 'critic-coverage', effort: 'high', schema: CRITIQUE, key: 'critic-coverage-v1' }),
  () => agent(`${context}\nAdversarially review these proposals for local operability, deterministic resume, CPU/RAM safety, dirty-worktree isolation, and inspectable outputs.\n${proposalText}`, { label: 'critic-operations', effort: 'high', schema: CRITIQUE, key: 'critic-operations-v1' }),
])).filter(Boolean)

phase('Synthesize')
const result = await agent(`${context}
Synthesize one implementation-ready design section from the independent proposals and critiques below.

Requirements for the answer:
- Select exact tools and version/provenance policy, but do not invent unverified version numbers.
- Define discovery -> compile -> spirv-val -> reflection -> classification data flow.
- Define what reflection can prove now versus what awaits R5 runtime layout policy.
- Define job and failure categories that do not mislabel non-entrypoint files as incompatible.
- Define deterministic manifest/cache/report schemas at a useful field level.
- Define R3-first then R2/R1 execution and heavy_ops serialization.
- Define artifacts and acceptance for the provisional scan.
- List unresolved decisions explicitly.
- Do not propose source implementation or claim the scan has run.

Proposals:
${proposalText}

Critiques:
${JSON.stringify(critiques, null, 2)}`, { label: 'design-synthesis', effort: 'xhigh', key: 'synthesis-v1' })

return result
