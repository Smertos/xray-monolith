export const meta = {
  name: 'xra161-vendor-dependencies',
  description: 'Vendor and independently review the pinned XRA-161 identity dependencies',
  phases: [
    { title: 'Implement', detail: 'One isolated production worker vendors exact pinned files and records mechanical provenance' },
    { title: 'Review', detail: 'A fresh read-only worker audits scope, pins, hashes, licensing, and leaf-only CMake wiring' },
  ],
}

const IMPLEMENTED = {
  type: 'object',
  additionalProperties: false,
  required: ['commit', 'worktree', 'files', 'pins', 'hashVerification', 'licenseVerification', 'staticChecks', 'caveats'],
  properties: {
    commit: { type: 'string' },
    worktree: { type: 'string' },
    files: { type: 'array', items: { type: 'string' } },
    pins: { type: 'array', items: { type: 'string' } },
    hashVerification: { type: 'array', items: { type: 'string' } },
    licenseVerification: { type: 'array', items: { type: 'string' } },
    staticChecks: { type: 'array', items: { type: 'string' } },
    caveats: { type: 'array', items: { type: 'string' } },
  },
}

const REVIEWED = {
  type: 'object',
  additionalProperties: false,
  required: ['verdict', 'blocking', 'nonblocking', 'verifiedPins', 'verifiedFiles', 'verifiedHashes', 'verifiedLicenses', 'verifiedCMake', 'scopeEvidence'],
  properties: {
    verdict: { type: 'string', enum: ['PASS', 'FAIL'] },
    blocking: { type: 'array', items: { type: 'string' } },
    nonblocking: { type: 'array', items: { type: 'string' } },
    verifiedPins: { type: 'array', items: { type: 'string' } },
    verifiedFiles: { type: 'array', items: { type: 'string' } },
    verifiedHashes: { type: 'array', items: { type: 'string' } },
    verifiedLicenses: { type: 'array', items: { type: 'string' } },
    verifiedCMake: { type: 'array', items: { type: 'string' } },
    scopeEvidence: { type: 'array', items: { type: 'string' } },
  },
}

const context = `
Repository: /extra/Projects/C++/xray-monolith
Linear issue: XRA-161, child of XRA-151
Required base commit: 930b1333951139f6e795bd230085b527f1e947ca

Implement only XRA-161: vendor the exact pinned production dependencies for the standalone tools/xra137 identity layer.

Owned production paths only:
- tools/xra137/vendor/**
- tools/xra137/THIRD_PARTY_PROVENANCE.md
- tools/xra137/CMakeLists.txt

Required immutable upstream inputs:
1. nlohmann/json v3.12.0, commit 55f93686c01528224f448c19128836e7df245f72:
   vendor the upstream single header and its MIT license.
2. ulfjack/ryu v2.0, commit 72e18e8d14d4392a4a3261f37cde248e4fbedbec:
   determine from upstream build metadata and vendor only the minimal upstream-approved binary64-to-decimal source/header/data set needed for d2s, plus the Apache-2.0 license. Include an upstream NOTICE only if one exists or the selected license requires one; record the determination explicitly.
3. okdshin/PicoSHA2 v1.0.1, commit 161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29:
   vendor the header and MIT license.

Network-independent staged inputs prepared by the orchestrator from the exact codeload commit URLs are available to this worker:
- /tmp/xra161-sources/nlohmann-json-55f93686.tar.gz from https://codeload.github.com/nlohmann/json/tar.gz/55f93686c01528224f448c19128836e7df245f72, SHA-256 67f4cdd9ca930c9c1e130af4a437c7fc98fab77a2846fc2d2a14b4943831f8ef
- /tmp/xra161-sources/ryu-72e18e8d.tar.gz from https://codeload.github.com/ulfjack/ryu/tar.gz/72e18e8d14d4392a4a3261f37cde248e4fbedbec, SHA-256 484b5f16b0c0eee01b10a4993fcda8c2cb7527a794f93239c594af31ae72c135
- /tmp/xra161-sources/picosha2-161cb3fc.tar.gz from https://codeload.github.com/okdshin/PicoSHA2/tar.gz/161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29, SHA-256 6cf473a00c98298d3ddee0aed853e3c799791f49dbc01c996ea46cb248e85802
Before using them, mechanically verify all three archive hashes and extract each archive yourself into a new temporary directory. Treat the codeload commit URL plus matching archive hash as the immutable retrieval evidence. Do not depend on or inspect any pre-extracted /tmp/xra161-sources/{json,ryu,picosha2} directory.

Provenance requirements:
- full upstream repository URLs;
- immutable commit revisions and release/tag context;
- exact raw retrieval URL for every vendored upstream file;
- exact retrieved file list;
- lowercase SHA-256 for every vendored upstream file, including license/NOTICE files;
- license selection and NOTICE determination;
- mechanically recompute every recorded hash from the resulting vendored file and compare it with the provenance record.

CMake requirements:
- wire these dependencies only in the tools/xra137 leaf CMake;
- do not add root/src/engine linkage or edit any path outside ownership;
- make headers/sources available for later production identity code without claiming that code already uses them;
- preserve standalone C++17 behavior.

Hard prohibitions:
- do not vendor cyberphone/json-canonicalization code or fixtures;
- do not write tests;
- do not configure CMake, build, compile, run tests, execute scanner binaries, compile shaders, or touch archives/game data/scripts;
- do not mutate Linear;
- do not edit the main worktree production paths;
- do not modify unrelated/user changes.

Work in the isolated OmegaCode worktree created for this agent. First verify HEAD equals the required base commit and inspect AGENTS.md plus the existing tools/xra137 leaf. Use the verified staged commit archives above; do not retry network or connector fetches. Use apply_patch for repository-authored edits, except that exact upstream file payloads may be copied from the worker's newly extracted verified archives into their owned vendor paths without retyping or transforming them. Static checks may include git diff/status, file listings, text searches, sha256sum, archive listings, and byte-for-byte comparisons against the newly extracted files. Commit the complete isolated slice with message 'XRA-161 vendor identity dependencies'. Return exact evidence. If Git metadata cannot be written, preserve the changed worktree, return an empty commit string plus its exact path, and do not edit production files elsewhere.
`;

phase('Implement')
const implemented = await agent(context, {
  label: 'implement-vendoring',
  effort: 'high',
  sandbox: 'danger-full-access',
  worktree: true,
  schema: IMPLEMENTED,
  key: 'xra161-implement-v1',
})

phase('Review')
const reviewed = await agent(`${context}
Fresh adversarial review only. Inspect the isolated implementation commit ${implemented.commit || '(no commit; inspect worktree)'} and worktree ${implemented.worktree}. Do not trust the implementer report. Independently inspect the diff and provenance, re-fetch or otherwise compare immutable upstream inputs when useful, recompute all vendored-file SHA-256 values, and inspect upstream Ryu build metadata to prove the selected d2s file set is sufficient and minimal. Verify license/NOTICE handling and that CMake wiring remains leaf-only and does not claim runtime use. Verify no forbidden files, tests, builds, artifacts, cyberphone fixtures, or unrelated edits exist. Do not edit, build, configure, test, execute binaries, commit, or mutate Linear. Return FAIL for any wrong pin, missing required source/header/data dependency, hash/provenance mismatch, license omission, path-scope violation, or engine/root linkage.`, {
  label: 'review-vendoring',
  effort: 'high',
  sandbox: 'danger-full-access',
  schema: REVIEWED,
  key: 'xra161-review-v1',
})

return { implemented, reviewed }
