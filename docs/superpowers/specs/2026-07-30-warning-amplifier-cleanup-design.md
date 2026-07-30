# Design: Native Warning Amplifier Cleanup

## Objective

Eliminate the four largest engine-owned warning amplifiers without warning
suppression, permissive compilation, or behavioral changes. Work proceeds in
this order:

1. incomplete-type template bodies;
2. functions declared inline but defined out of line;
3. mutable-string interfaces receiving string literals;
4. deprecated top-level comma expressions in Luabind registration blocks.

Dependencies remain outside this pass unless an engine change cannot be
validated without a narrowly scoped compatibility correction.

## Baseline

The latest complete clean native GCC R5 build reports:

- 2,429 incomplete-type warning emissions across 263 source sites;
- 887 inline-used-but-never-defined emissions across 53 source sites;
- 431 `-Wwrite-strings` emissions across 257 source sites;
- 165 `-Wcomma-subscript` emissions across 165 source sites.

The first two families are structural and heavily repeated through headers.
The latter two are independent language-modernization passes.

## Structural Cleanup

### Inline declarations

Functions declared with `IC` in headers but defined in implementation files
are not inline definitions. Remove `IC` from those declarations and matching
definitions. Keep genuinely small, header-defined functions inline.

The highest-amplification root is `CUIWindow::GetAbsoluteRect`, whose header
declaration is included throughout the UI. Other roots include memory-space,
movement, AI object-location, and game-mode helpers.

### Incomplete template bodies

Template bodies may call members only when the required class definition is
complete at the definition point. Resolve each root using the narrowest safe
seam:

1. Include the complete type in the owning `_inline.h` when that does not
   create an include cycle.
2. If an include would create a cycle, move the non-template portion behind an
   out-of-line helper and keep the template dependent only on the helper's
   declared interface.
3. Do not add broad definitions to foundational public headers merely to make
   transitive includes compile.

Work root-first through memory managers, location selectors, ALife registry
access, movement/restriction managers, and then the remaining low-frequency
sites. Preserve public APIs and runtime behavior.

## String Const-Correctness

Classify every engine-owned `-Wwrite-strings` site before editing:

- Literal lookup tables become arrays of immutable pointers, normally
  `const char* const`.
- Read-only locals and fields become `LPCSTR` or `const char*`.
- Function parameters become `const char*` only after all implementations and
  callers confirm that the text is never mutated.
- APIs that genuinely modify text receive explicit writable buffers or local
  copies.

Do not use `const_cast` to hide an incorrect interface. Constness must propagate
to the narrowest truthful boundary.

## Luabind Registration Grammar

Keep Luabind's existing `scope::operator,` chain, registration order, and
ownership behavior. Modernize call-site grammar by explicitly parenthesizing
the complete comma expression passed to `module_::operator[]` or
`namespace_::operator[]`:

```cpp
module(L)
[
    (class_<A>("a"),
     class_<B>("b"))
];
```

This makes the intended overloaded comma expression explicit under C++20
without redesigning Luabind or changing registration behavior.

## Commit Structure

Implementation is split into reviewable commits:

1. correct misplaced inline declarations;
2. complete or bridge incomplete template dependencies;
3. const-correct engine string interfaces;
4. modernize Luabind registration expressions.

If a root requires several inseparable files to preserve compilation, those
files remain in the same commit.

## Validation

After each phase:

- run static checks over the changed files;
- run an incremental native GCC R5 build;
- audit the phase's warning family in the resulting log.

After all native phases:

- run a clean native GCC R5 build through `tools/run-heavy` with at most four
  compiler jobs;
- confirm zero engine-owned occurrences of all four selected warning families;
- report dependency diagnostics separately;
- run native tests;
- build MinGW R5 only after native GCC succeeds;
- do not add `-Wno-*`, diagnostic pragmas, warning filtering, or
  `-fpermissive`.

The known native R5 source-contract parser failure is reported separately if
it remains unchanged.

## Stop Condition

The pass is complete when all four selected warning families have zero
engine-owned occurrences in the complete native build log, native tests show
no new failures, MinGW R5 compiles successfully, implementation commits are
reviewable, and the worktree is clean.
