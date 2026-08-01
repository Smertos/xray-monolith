# Native POSIX Rescan Path Design

## Objective

Keep loose files registered when the native Linux file locator rescans a directory.
This must let the native R5 build load the same game scripts as the MinGW build.

## Evidence

The native R5 executable starts Vulkan and creates its swapchain. It then fails
while loading `dxml_core.script` because the `slaxml` namespace is missing.

The same smoke copy reaches level loading with the current MinGW executable.
The loose `slaxml.script` file exists and is readable.

The native locator initially registers `slaxml.script`. A later script-directory
rescan removes it. During that rescan, `flNeedCheck` is enabled and `ignore_path`
passes a path with backslashes directly to POSIX `access()`. The check fails, so
the locator does not register the loose file again.

After path verification is fixed, native loading reaches `scopeRadii.script`.
The locator's lowercase lookup key loses the file's physical case and Linux
tries to open `scoperadii.script`. Windows hides this problem because its file
lookup is case-insensitive.

## Decision

On POSIX only, `ignore_path` will copy the input path, convert backslashes to
forward slashes with the existing platform helper, and pass the copy to
`access()`.

POSIX loose-file entries will also retain their case-preserving physical path.
The existing lowercase name remains the locator key. Loose-file reads use the
physical path after lookup. Archive entries keep their current behavior.

Windows behavior will not change. Locator keys will not change. Archive lookup,
rescan ownership, and script loading will not change.

## Rejected Alternatives

- Do not normalize all locator paths before rescans. That can change VFS key
  behavior beyond this failure.
- Do not disable physical-file checks on POSIX. That would keep stale entries.
- Do not add a fallback in the Lua loader. The loader is only a consumer of the
  incorrect file-locator state.

## Validation

1. Build the native `linux-r5-vulkan` preset through `tools/run-heavy` with at
   most four compiler jobs.
2. Stage only the new native executable in `_build/runtime/anomaly-smoke/bin/`.
3. Run the direct `quicksave_4` smoke test on the RTX 3050.
4. Confirm that `slaxml`, `dxml_core`, and the other core scripts load.
5. Confirm that the loading confirmation is dismissed and gameplay begins.
6. Retain the native log and check it for fatal errors and Vulkan validation
   errors.
7. Run the focused tests, then build the MinGW R5 preset as the portability
   check.

## Stop Condition

The task is complete when native R5 reaches gameplay from `quicksave_4`, no new
test failure appears, MinGW still links, and the worktree contains no temporary
diagnostic code.
