# Engine Warning Modernization Design

## Objective

Eliminate the engine-owned native GCC warnings previously grouped as:

- high-amplification type, random-number, and preprocessor warnings; and
- mechanical semantic warnings from obsolete syntax, numeric `NULL`, enum
  conversions, and implementation-file pragmas.

The cleanup must fix source code rather than suppress diagnostics. It must not
change observable engine behavior.

## Scope

This pass covers engine-owned code under `src/`, excluding bundled third-party
sources. Forked dependency code is also excluded unless it is inseparable from
an engine-owned warning site. The bundled crypto integration is one explicit
exception: after native validation, fix the known MinGW DSA/OpenSSL
compatibility blocker and continue the cross-build.

The selected warning families are:

- `-Wchanges-meaning`
- `-Wvolatile`
- `-Wendif-labels`
- `-Wconversion-null`
- `-Wregister`
- `-Wdeprecated-enum-enum-conversion`
- `-Wdeprecated-enum-float-conversion`
- `-Wpragma-once-outside-header`
- the `LUABIND_NO_EXCEPTIONS` macro redefinition
- the malformed engine `#pragma pack(pop[, id])`

No `-Wno-*` options, diagnostic suppression pragmas, output filtering, or
warning allowlists will be added.

## Modernization Policy

Modernize a construct when the change is local and its behavior is explicit:

- Rename the internal `CActionPlanner::CProblemSolver` convenience alias to
  `problem_solver_type`. The alias currently has the same name as the global
  `CProblemSolver` class template it denotes. Renaming only the internal alias
  removes that lookup collision without changing the base class, layout, or
  public behavior.
- Remove obsolete `volatile` from `CRandom` state. The existing generator is
  stateful and unsynchronized; `volatile` does not provide thread safety.
- Remove obsolete `register` storage specifiers.
- Replace numeric uses of `NULL` with type-correct values such as `nullptr`,
  `false`, an explicit zero, or an enum value.
- Make intentional enum-to-number boundaries explicit.
- Guard each `LUABIND_NO_EXCEPTIONS` declaration against an existing
  definition. It is a valueless feature switch, so the first declaration
  remains authoritative and later include paths retain the same setting
  without a macro redefinition.

Preserve compatibility when a rename would cascade through established public
engine APIs:

- Keep the widely consumed `CGraphAbstract::CVertex` and
  `CGraphAbstract::CEdge` aliases, but qualify their global source templates as
  `::CVertex` and `::CEdge`.
- Remove `#pragma once` from implementation files.
- Rewrite labelled `#endif` directives as standard comments and correct the
  malformed pack pragma.

## Implementation Slices

1. Fix high-amplification type aliases, random state, and labelled directives.
2. Remove obsolete syntax and correct preprocessor usage.
3. Replace numeric `NULL` and make enum conversions explicit.

Each slice should remain independently reviewable. Files changed by a slice
must be staged explicitly so unrelated work cannot enter its commit.

## Validation

1. Run static diff checks.
2. Run a clean native GCC R5 build through `tools/run-heavy`, with at most four
   compiler jobs.
3. Audit the complete saved build log for every selected diagnostic.
4. Run the native test suite.
5. Attempt MinGW only after native GCC succeeds. Diagnose and fix the known
   bundled-crypto DSA/OpenSSL declaration failure, then continue the cross-build
   to expose any subsequent blocker.

Third-party warnings must be reported separately rather than counted as failed
engine cleanup.

## Stop Condition

Stop when every selected engine-owned warning is absent from the complete
native GCC build log, the native build succeeds, the known MinGW crypto blocker
is fixed, and validation results and remaining third-party or cross-build
warnings are documented.
