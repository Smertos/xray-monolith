export const meta = {
  name: 'xra164-jcs-primitives',
  description: 'Implement and statically review the frozen XRA-164 canonical identity primitives',
  phases: [
    { title: 'Implement', detail: 'Implement the frozen production-only JCS, number, UTF-8, and SHA-256 primitives in an isolated worktree' },
    { title: 'Commit fallback', detail: 'Commit an already-complete worktree only if the implementation agent could not write Git metadata' },
    { title: 'Review', detail: 'Fresh adversarial static review of the completed isolated worktree' },
  ],
}

const IMPLEMENTATION_SCHEMA = {
  type: 'object',
  additionalProperties: false,
  required: ['worktreePath', 'commit', 'files', 'summary', 'staticChecks', 'metadataBlocked'],
  properties: {
    worktreePath: { type: 'string' },
    commit: { type: ['string', 'null'] },
    files: { type: 'array', items: { type: 'string' } },
    summary: { type: 'string' },
    staticChecks: { type: 'array', items: { type: 'string' } },
    metadataBlocked: { type: 'boolean' },
  },
}

const COMMIT_SCHEMA = {
  type: 'object',
  additionalProperties: false,
  required: ['commit', 'worktreePath', 'summary'],
  properties: {
    commit: { type: 'string' },
    worktreePath: { type: 'string' },
    summary: { type: 'string' },
  },
}

const REVIEW_SCHEMA = {
  type: 'object',
  additionalProperties: false,
  required: ['verdict', 'commit', 'findings', 'contractChecks', 'scopeChecks', 'summary'],
  properties: {
    verdict: { enum: ['PASS', 'FAIL'] },
    commit: { type: 'string' },
    findings: {
      type: 'array',
      items: {
        type: 'object',
        additionalProperties: false,
        required: ['severity', 'file', 'line', 'problem', 'impact', 'fix'],
        properties: {
          severity: { enum: ['blocking', 'major', 'minor'] },
          file: { type: 'string' },
          line: { type: 'integer', minimum: 1 },
          problem: { type: 'string' },
          impact: { type: 'string' },
          fix: { type: 'string' },
        },
      },
    },
    contractChecks: { type: 'array', items: { type: 'string' } },
    scopeChecks: { type: 'array', items: { type: 'string' } },
    summary: { type: 'string' },
  },
}

const base = args?.base || '4c749d829ddd023727b9c654fa661b227c3b48ec'

phase('Implement')
log(`Implementing XRA-164 from base ${base} in one isolated worktree; no build or tests.`)
const implementation = await agent(`
You own the production implementation for Linear XRA-164 in an isolated Git worktree based on ${base}.

You are not alone in the repository. Preserve and do not revert any unrelated work. Your ownership is EXACTLY:
- tools/xra137/CMakeLists.txt
- tools/xra137/include/xra137/result.hpp
- tools/xra137/include/xra137/utf8.hpp
- tools/xra137/include/xra137/sha256.hpp
- tools/xra137/include/xra137/jcs_number.hpp
- tools/xra137/include/xra137/jcs_value.hpp
- tools/xra137/include/xra137/jcs_writer.hpp
- tools/xra137/src/utf8.cpp
- tools/xra137/src/sha256.cpp
- tools/xra137/src/jcs_number.cpp
- tools/xra137/src/jcs_value.cpp
- tools/xra137/src/jcs_writer.cpp

Read AGENTS.md, tools/xra137/CMakeLists.txt, the vendored Ryu/PicoSHA2 headers and relevant provenance before editing. Implement the frozen production-only contract:

1. result.hpp exposes explicit ErrorCode/Error and state-checked Result<T>/Result<void>. No exceptions as ordinary control flow, no ambiguous value/error state, and safe move-only payload support.
2. Utf8String is immutable after successful strict validation. One decoder implementation is reused by validation, Unicode scalar iteration, UTF-16 sort-key construction, and JCS escaping. Reject malformed UTF-8, overlong encodings, surrogates, and values above U+10FFFF. Do not normalize.
3. Sha256 is a move-only bounded stateful PicoSHA2 wrapper: bounded update chunks, checked byte counts, cached idempotent finish, update-after-finish rejection, exact 32-byte digest, local strict lowercase hex. Never expose PicoSHA2 types publicly.
4. format_jcs_number is an exact private Ryu-to-ECMAScript binary64 wrapper. Require compile-time IEC-559 radix-2 64-bit double. Classify nonfinite/zero by IEEE bits, reject NaN/Inf, map both zeros to "0", accept only strict Ryu grammar, and reproduce ECMAScript/JCS spelling: fixed form exactly for scientific exponent -6 through 20 inclusive, normalized lowercase scientific form otherwise, explicit '+' only for nonnegative scientific exponent. Locale independent. Do not use streams, printf, to_chars, or floating conversion fallback.
5. JcsValue is immutable with a private recursive node implementation compatible with C++17. Expose typed factories, const observation sufficient for the writer, and no generic mutable escape hatch. ArrayBuilder/ObjectBuilder are move-only one-shot builders; all mutation methods and finish reject use after finish/move-invalid state. ObjectBuilder rejects duplicates using decoded UTF-8 key equality before sorting.
6. Integer factories admit exactly those signed/unsigned integers representable as binary64, using integer bit logic only. Handle INT64_MIN without overflow and accept aligned integers above 2^53 when exactly representable. Do not decide admission via unsafe float-to-int round trips.
7. Object ordering uses unsigned UTF-16 code units lexicographically, including supplementary scalar surrogate-pair expansion. JCS escaping is exact: quote/backslash short escapes, lowercase \\b/\\t/\\n/\\f/\\r, lowercase \\u00xx for remaining U+0000..U+001F, no slash escaping, no non-ASCII escaping, no whitespace.
8. ByteSink has all-bytes-or-error write semantics. Canonical writer is fail-closed, preserves the first error, checks size/count overflow, and hashes/counts bytes only AFTER a sink accepts the complete span. A failed write yields no digest. Do not add rollback semantics that the sink contract cannot honor.
9. Add xra137_identity STATIC as a standalone C++17 leaf with a public include path and PRIVATE linkage to xra137_identity_dependencies. Do not link xra137_scanner or xra137_dxc_harness to it.

Out of scope and forbidden: tests; configure/compile/build/run; scanner execution; network; parser/SAX/nlohmann use; schemas; identity documents/models; filesystem publication; CLI changes; root src/engine linkage; game scripts/data/archive changes.

Perform only lightweight static source checks (git diff/status, rg, careful reading). Attempt to commit ONLY the owned production files with message "XRA-164 implement canonical identity primitives". If Git metadata is denied, leave the completed worktree intact and report metadataBlocked=true, commit=null, and the absolute pwd. Otherwise report the exact commit and metadataBlocked=false. Never claim a build or test.
`, {
  label: 'xra164:implement',
  effort: 'high',
  sandbox: 'workspace-write',
  worktree: true,
  schema: IMPLEMENTATION_SCHEMA,
  key: 'xra164-implement-v1',
})

let committed = implementation
if (!implementation.commit) {
  phase('Commit fallback')
  log('Implementation is complete but Git metadata was blocked; assigning one fresh commit-only agent to the preserved worktree.')
  committed = await agent(`
This is a commit-only handoff for completed XRA-164 production work at ${implementation.worktreePath}.
Do not edit source. Do not build, configure, compile, run, or test. Inspect git status and diff only enough to verify the change set is confined to:
- tools/xra137/CMakeLists.txt
- tools/xra137/include/xra137/{result.hpp,utf8.hpp,sha256.hpp,jcs_number.hpp,jcs_value.hpp,jcs_writer.hpp}
- tools/xra137/src/{utf8.cpp,sha256.cpp,jcs_number.cpp,jcs_value.cpp,jcs_writer.cpp}
Preserve all unrelated work. Commit only those files with message "XRA-164 implement canonical identity primitives" and report the exact commit and absolute worktree path. If files outside ownership are changed, stop and report rather than touching them.
`, {
    label: 'xra164:commit-only',
    effort: 'low',
    sandbox: 'workspace-write',
    cwd: implementation.worktreePath,
    schema: COMMIT_SCHEMA,
    key: 'xra164-commit-fallback-v1',
  })
}

phase('Review')
log(`Fresh adversarial static review of commit ${committed.commit}; no build or tests.`)
const review = await agent(`
Act as a fresh adversarial reviewer for XRA-164. Work read-only in ${committed.worktreePath}. Review commit ${committed.commit} against parent ${base} and the frozen contract below. Do not edit, build, configure, compile, run, or test.

Scope must be exactly the owned CMake/header/source files. Confirm scanner/harness remain unlinked and no root/src/engine linkage exists. Inspect every changed line plus relevant vendored Ryu/PicoSHA2 APIs.

Try hard to find concrete correctness failures, especially:
- Result state safety, move-only support, and moved-from behavior;
- strict UTF-8 rejection and shared decoding logic;
- immutable C++17 recursive JcsValue with no mutable escape hatch;
- builder use-after-finish/move and duplicate decoded-key rejection;
- unsigned UTF-16 code-unit ordering and supplementary pairs;
- exact JCS escaping;
- exact integer representability via unsigned bit logic, including INT64_MIN, 2^53 boundaries, aligned values above 2^53, and uint64 extremes;
- Ryu grammar validation and exact ECMAScript cutovers at 1e-6/1e-7 and 1e20/1e21, zero/nonfinite classification, exponent sign/spelling, and locale independence;
- bounded PicoSHA2 state, finish/update rules, exact 32-byte output, lowercase hex;
- ByteSink all-or-error contract, first-error preservation, size/count overflow, and hashing/counting only accepted bytes;
- CMake leaf target and private dependency linkage.

Forbidden scope remains: tests, parser/SAX/nlohmann, schemas, identities, filesystem publication, CLI/scanner behavior, build claims.

Return PASS only if there are no blocking or major correctness findings. Every finding must cite an exact file and line and explain impact plus a specific fix. Minor findings may coexist with PASS only if they do not violate the frozen contract.
`, {
  label: 'xra164:adversarial-review',
  effort: 'high',
  sandbox: 'read-only',
  cwd: committed.worktreePath,
  schema: REVIEW_SCHEMA,
  key: 'xra164-review-v1',
})

return { base, implementation, committed, review }
