# Modern Core Compatibility Design

## Objective

Remove the current macro-redefinition and deprecated `hash_map` build warnings
without creating a repository-wide mechanical rewrite of legacy boolean
constants.

## Design

- Delete the duplicate `TRUE` and `FALSE` definitions from `xrCore/_types.h`.
  Windows continues to obtain these compatibility constants from its platform
  headers, while the POSIX platform shim retains its guarded definitions for
  legacy Win32-shaped engine interfaces.
- Remove the engine `ALIGN` macro definitions and replace their few active
  consumers with standard C++ `alignas`.
- Stop including the non-standard `<hash_map>` and `<hash_set>` headers.
  Implement the `xr_hash_map`, `xr_hash_multimap`, `xr_hash_set`, and
  `xr_hash_multiset` compatibility wrappers with the corresponding standard
  `std::unordered_*` containers on every supported compiler.
- Preserve the existing `xalloc` allocator and the wrappers' `u32 size()`
  compatibility behavior.

## Scope

This change does not replace every legacy `TRUE` and `FALSE` use with C++
boolean literals. That would touch hundreds of files without improving the
public compatibility seam. It also does not clean unrelated compiler or
Vulkan validation warnings.

## Validation

- Confirm the deprecated hash headers and duplicate macro definitions are gone
  with focused static searches.
- Run `git diff --check`.
- Build the native Linux R5 engine target.
- Build the MinGW R5 executable to cover the Windows compiler/platform path.

## Stop Condition

Both builds succeed and no longer emit the `TRUE`, `FALSE`, `ALIGN`, or
deprecated `<hash_map>` warning classes.
