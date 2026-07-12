export const meta = {
  name: 'xra170-json-number-shadow',
  description: 'Implement and adversarially review the bounded JSON number shadow primitive',
  phases: [
    { title: 'Implement', detail: 'One isolated worker implements and commits the frozen XRA-170 production contract' },
    { title: 'Review', detail: 'A fresh read-only adversary statically audits the committed production slice' },
  ],
}

const IMPLEMENTED = {
  type: 'object',
  additionalProperties: false,
  required: ['commit', 'files', 'summary', 'staticChecks'],
  properties: {
    commit: { type: 'string' },
    files: { type: 'array', items: { type: 'string' } },
    summary: { type: 'string' },
    staticChecks: { type: 'array', items: { type: 'string' } },
  },
}

const REVIEWED = {
  type: 'object',
  additionalProperties: false,
  required: ['verdict', 'blocking', 'nonblocking', 'evidence'],
  properties: {
    verdict: { type: 'string', enum: ['PASS', 'FAIL'] },
    blocking: { type: 'array', items: { type: 'string' } },
    nonblocking: { type: 'array', items: { type: 'string' } },
    evidence: { type: 'array', items: { type: 'string' } },
  },
}

const contract = `
Repository: /extra/Projects/C++/xray-monolith
Linear issue: XRA-170 (do not read or mutate Linear)
Base commit: a69a2bc9295166d2f31b5dc5867e32c1cf3e97d6

Read AGENTS.md first. You are not alone in this repository: preserve every unrelated and user-owned dirty change, never revert others, and operate only in your isolated worktree.

Scope is production-only and exact:
- May modify only tools/xra137/include/xra137/result.hpp and tools/xra137/CMakeLists.txt.
- May add only tools/xra137/include/xra137/json_number_shadow.hpp and tools/xra137/src/json_number_shadow.cpp.
- Must not edit tests, vendor files, provenance, parser/SAX/schema code, root CMake, src/**, engine code, docs, game data, scripts, archives, or any other path.
- No build, configure, compile, test, executable run, network access, Linear mutation, or heavy command. Static source inspection and git diff/status are the only validation.

Frozen public API contract in namespace xra137:
- JsonNumberShadowLimits has size_t max_input_bytes, max_number_tokens, and max_number_token_bytes. There are no hidden/default ceilings. Caller values are exact; zero means zero allowed usage.
- JsonNumberLexicalFlags has bool negative, has_fraction, has_exponent, and underflowed_to_zero.
- JsonNumberRecord is immutable to callers and owns a double value, uint64_t binary64 bits, size_t byte offset, size_t byte length, and lexical flags. Public const getters are value(), binary64_bits(), offset(), length(), and flags(); construction is private to the scanner implementation.
- JsonNumberShadow is immutable to callers, privately owns a std::string shadow and std::vector<JsonNumberRecord>, and exposes bytes() as std::string_view and numbers() as const std::vector<JsonNumberRecord>&. Construction is private to the scanner implementation.
- Result<JsonNumberShadow> make_json_number_shadow(std::string_view input, const JsonNumberShadowLimits& limits).
- No vendor type appears in any public header.
- Add only ErrorCode::invalid_json and ErrorCode::resource_limit_exceeded to the existing enum; reuse invalid_number, invalid_state, and internal_error where appropriate.

Frozen behavior:
- Reject an input larger than max_input_bytes as resource_limit_exceeded before copying or reserving from it. Reject a UTF-8 BOM only when its exact three bytes occur at byte offset zero, and reject any raw NUL byte anywhere, both as invalid_json.
- Produce a same-length owned copy. Scan bytes outside JSON strings; string tracking must be quote-aware and escape-aware so escaped quotes/backslashes cannot expose string contents. This layer is not the full JSON parser and must not introduce parser/SAX/schema validation.
- Outside strings, discover number starts at '-' or an ASCII digit and use an explicit RFC 8259 number DFA to take the longest valid prefix. Do not require or inspect delimiters around a discovered prefix. Invalid '-' starts remain untouched. Later parser validation owns surrounding JSON grammar.
- Enforce max_number_token_bytes on every accepted token and max_number_tokens before appending every record. Zero limits therefore reject the first corresponding usage. Use subtraction-checked bounds/arithmetic; do not form unchecked offset+length or input-size-derived allocations.
- Before the first fast_float conversion, require fegetround() == FE_TONEAREST. Do not call fesetround or otherwise change the caller's floating-point environment. Return invalid_state if the guard fails. Do not require the guard when no conversion occurs.
- Parse each exact DFA span with fast_float's JSON mode and require full-span consumption. Finite successful parses are accepted. A result_out_of_range parse is accepted only when the produced value is zero, representing underflow; overflow, nonzero out-of-range, nonfinite values, partial spans, or other conversion errors are invalid_number.
- Normalize every accepted positive or negative zero to positive double zero and positive-zero binary64 bits. Preserve the token's lexical negative flag and set underflowed_to_zero only for accepted result_out_of_range zero. Derive has_fraction and has_exponent from the accepted lexical token.
- Store the double's exact binary64 bits without aliasing undefined behavior. For each accepted token replace its first shadow byte with ASCII '0' and every remaining byte in that span with ASCII space, preserving total byte length and all unrelated bytes.
- Error paths must not expose a partially built object. Messages should be deterministic and useful without embedding vendor types.

CMake contract:
- Add static target xra137_json_number_shadow containing only src/json_number_shadow.cpp.
- Require C++17 with extensions off, publish only tools/xra137/include, and link xra137_identity_dependencies PRIVATE. Do not link the new target into executables or xra137_identity yet.

Implementation quality:
- Prefer a small explicit DFA and checked helper functions over clever parsing shortcuts.
- Keep public headers self-contained and vendor-independent.
- Use apply_patch for edits. Review the final diff and path scope statically.
- Commit the production slice with exact message: XRA-170 add bounded JSON number shadow
`;

phase('Implement')
const implemented = await agent(`${contract}
Implement the complete frozen contract. Do not write tests and do not run any build-like command. Commit only the four allowed production paths. Return the exact commit hash, exact file list, concise behavior summary, and static checks performed.`, {
  label: 'implement-number-shadow',
  effort: 'high',
  sandbox: 'workspace-write',
  worktree: true,
  schema: IMPLEMENTED,
  key: 'implement-number-shadow-v1',
})

phase('Review')
const reviewed = await agent(`${contract}
Fresh adversarial static review only. Inspect commit ${implemented.commit} with git show and related frozen base sources. Try to refute compliance, emphasizing DFA edge cases, string escape state, longest-prefix semantics without delimiter gating, zero-valued ceilings, subtraction-safe arithmetic, FE_TONEAREST timing and non-mutation, fast_float full-span/out-of-range behavior, positive-zero normalization, exact bit storage, immutability/ownership, error taxonomy, public dependency leakage, CMake visibility/linkage, and forbidden scope. Do not edit, build, configure, compile, test, execute project binaries, commit, use network, or mutate Linear. PASS only if there is no concrete blocking defect.`, {
  label: 'review-number-shadow',
  effort: 'high',
  sandbox: 'read-only',
  schema: REVIEWED,
  key: 'review-number-shadow-v1',
})

return { implemented, reviewed }
