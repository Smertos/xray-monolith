# vcxproj-to-CMake Audit Workflow

Issue: XRA-12

The CMake migration uses a small parser plus manual review. The parser extracts the Visual Studio side of the build contract. CMake target files remain hand-authored so compiler, platform, and dependency decisions stay explicit.

## Script

Use `tools/build/vcxproj_audit.py`:

```sh
tools/build/vcxproj_audit.py src/xrCore/xrCore.vcxproj src/xrEngine/xrEngine.vcxproj src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj
tools/build/vcxproj_audit.py --format json src/xrCore/xrCore.vcxproj > /tmp/xrCore-vcxproj-audit.json
```

The script captures:

- project configurations
- global project identity
- imported MSBuild property sheets, including `Common.props`
- configuration property groups
- source files
- header files
- resource files
- image, library, custom build, and other non-source items
- item-level exclusions
- include directories
- preprocessor definitions
- PCH settings and per-file PCH overrides
- project references
- link libraries and library directories
- output target names

## Review Checklist

For each CMake target, compare the CMake definition against the matching `.vcxproj` audit:

- The CMake source list accounts for every non-excluded `ClCompile` item for the selected configuration.
- Every exclusion is either mirrored with a target-local condition or documented as an intentional difference.
- Include directories are represented as target include directories, not global include state.
- Preprocessor definitions are represented as target compile definitions, with variant differences preserved.
- PCH creation and use are preserved or explicitly disabled for a compiler-specific reason.
- Project references are represented as target link dependencies.
- Imported property sheets are reviewed for inherited macros, include paths, output directories, and default compiler/linker settings.
- Static-library link dependencies that MSBuild stores on a library target are propagated to the final executable when needed.
- `Library`, `Image`, and `CustomBuild` items are either represented in CMake or tracked as intentional follow-up work.
- Resource files are either compiled through `windres`/MSVC resource handling or intentionally gated with a tracked reason.
- Output names match `TargetName` for the selected configuration unless a tracked packaging decision intentionally names a co-distributed executable differently, such as `ProfiledDX11.exe`.

## First Targets

Apply the workflow to these targets before broad rollout:

- `src/xrCore/xrCore.vcxproj`
- `src/xrEngine/xrEngine.vcxproj`
- `src/Layers/xrRenderPC_R4/xrRender_R4.vcxproj`

These cover core library behavior, final executable behavior, renderer static-library behavior, project references, resources, output names, PCH overrides, and DirectX link assumptions.
