# R5 Runtime HLSL-to-SPIR-V Design

Status: approved in Plannotator on 2026-07-27.

## Objective

Make R5 load R4 HLSL through the engine virtual filesystem and compile
vertex/pixel shaders to SPIR-V through DXC when R5 requests them. R4 remains
unchanged.

The first production slice ends when R5 successfully loads the real Anomaly
shader sources from archives, compiles the game-derived vertex/pixel pipelines
needed by the active frame, renders the existing smoke save, and subsequently
reuses its persistent cache.

## Chosen Approach

Mirror R4's request-driven lifecycle, with an optional finite startup prewarm:

1. R5 requests a named shader stage.
2. The engine VFS loads `r3\<name>.vs` or `r3\<name>.ps`.
3. DXC resolves includes through the same VFS.
4. R5 checks or creates a persistent SPIR-V cache entry.
5. Vulkan creates the shader module and pipeline.
6. Later requests reuse the in-memory pipeline.

After the VFS is mounted, R5 may request and precompile the finite pipeline set
needed for its loading screen and initial world render. It must not inventory
or compile the entire shader corpus.

Alternatives rejected for this slice:

- Eager corpus compilation unnecessarily compiles shaders the active level
  never uses.
- Build-time-only compilation cannot see shaders supplied by game archives or
  loose overrides.
- Vendoring and compiling DXC's LLVM-based source would make ordinary engine
  builds much larger and slower.

## DXC Dependency

Pin Microsoft DXC `v1.9.2602.24`.

Vendor only the required official release artifacts, headers, licenses, and
provenance:

- Windows x64: `dxcompiler.dll` and `dxcompiler.lib`.
- Linux x86-64: `libdxcompiler.so`.
- Shared API headers and applicable license files.
- `dxil.dll` or `libdxil.so` only if an actual SPIR-V runtime probe demonstrates
  that it is required.
- Do not bundle the `dxc` command-line executable.

Expose one renderer-neutral CMake dependency, `xray::dxc`:

- Windows/MinGW uses the official import library and stages `dxcompiler.dll`.
- Linux links the official shared library and stages it with an appropriate
  runtime search path.
- R4 and non-DXC executables do not link or stage DXC.
- A small MinGW compatibility wrapper supplies explicit DXC interface GUIDs
  because MinGW does not implement DXC's `__declspec(uuid)` declarations
  correctly.

Both official artifacts have passed API-link probes. The Linux library also
compiled a Vulkan 1.3 SPIR-V module that passed `spirv-val`.

## Module Boundaries

Add a renderer-neutral `xrShaderCompiler` CMake target under
`src/xrShaderCompiler`. It owns:

- The DXC API and lifetime.
- Renderer-neutral shader stages, compile requests, macro lists, and compiler
  arguments.
- Source/include resolver callbacks.
- Diagnostic extraction.
- Returned SPIR-V bytes and compiler identity.

`xrShaderCompiler` must not depend on R5, Vulkan, X-Ray archives, global `FS`,
or an R5 cache policy. R4 or a future R6 renderer can reuse it with their own
profiles, arguments, and source providers.

Keep `R5ShaderSourceProvider` and the R5 cache/pipeline integration inside the
`xrRenderPC_R5` CMake project. This adapter:

- Resolves top-level files and includes through X-Ray's VFS.
- Defines R5's override order.
- Owns the R5 cache namespace and identity policy.
- Translates R5 pipeline requests into renderer-neutral compiler requests.

Future renderers must supply their own provider and caching policy rather than
adding renderer knowledge to `xrShaderCompiler`.

## Source and Include Resolution

Top-level sources use R4 naming:

- Vertex: `$game_shaders$/r3/<name>.vs`
- Pixel: `$game_shaders$/r3/<name>.ps`

Includes use an R5 override followed by R4-compatible fallback:

1. `$game_shaders$/r5/<include>`
2. `$game_shaders$/r3/<include>`
3. `$game_shaders$/<include>`

The provider returns source bytes directly from `IReader`; it never extracts an
archive to disk. The same path therefore handles packed archives and loose
game-data overrides according to existing VFS precedence.

Only vertex and pixel stages are supported initially. Geometry, hull, domain,
and compute stages are explicitly deferred.

## Compilation Contract

Initial profiles and arguments:

```text
vertex:   -T vs_6_0 -E main
fragment: -T ps_6_0 -E main

-spirv
-fspv-target-env=vulkan1.3
-fspv-reflect
-Zpr
-HV 2016
-D USE_DX11=1
```

Pipeline-specific R4 macros such as `USE_LM_HEMI=1` are part of each compile
request and cache identity.

The initial integration replaces R5's hand-written bootstrap shader modules
with corresponding game shader recipes. Initial mappings are established from
the R4 blender sources and verified against compiled SPIR-V:

- Debug position/color: `editor.vs` plus `simple_color.ps`.
- Non-lightmapped world geometry: `deffer_base_flat.vs` plus
  `deffer_base_flat.ps`.
- Lightmapped world geometry: `deffer_base_lmh_flat.vs` plus
  `deffer_base_lmh_flat.ps`.
- Compose: `combine_1.vs` plus `combine_1_nomsaa.ps`.
- Textured screen/UI work begins from R4's `stub_notransform_t.vs` screen-pass
  recipes. The matching pixel shader and vertex contract must be selected from
  the actual R4 blender that owns each active R5 UI request.

The compiler interface is generic for later vertex/pixel shaders, but this
slice does not claim automatic compatibility with the entire R4 corpus.
Further shaders are admitted only after their Vulkan resource bindings and
pipeline contracts are demonstrated.

## Shader-Driven Vulkan Contract

The compiled game shaders and their R4 blender recipes define the pipeline. R5
must not preserve a bootstrap Vulkan layout merely because it matches the old
hand-written shaders.

For every admitted shader pair, capture and verify:

- Vertex inputs and fragment outputs.
- Descriptor bindings and descriptor types.
- Constant-buffer layout.
- Sampler requirements.
- Color/depth attachment formats.
- Blend, depth, stencil, cull, and topology state from the owning R4 blender.

Use that evidence to update the R5 descriptor layouts, vertex declarations,
render targets, and pipeline state. Fixed explicit contracts are acceptable for
the first admitted recipes, but tests must reject SPIR-V whose reflected
contract no longer matches them.

Vulkan 1.3 dynamic rendering, synchronization2, and promoted dynamic state may
be used whenever they remove unnecessary render-pass objects or pipeline
variants. They are implementation tools, not separate renderer migrations.

## Cache Behavior

Use a separate cache namespace:

```text
$app_data_root$/shaders_cache/r5/
```

A cache identity includes:

- Shader name and stage.
- Top-level source bytes.
- Recursively resolved include bytes in resolution order.
- Entry point and target profile.
- Ordered macro set.
- Complete normalized DXC argument list.
- Pinned DXC version.
- R5 cache schema version.

Reuse the existing engine CRC facilities for the initial cache record rather
than adding another hashing dependency. Store both source/configuration CRC and
compiled SPIR-V CRC. A mismatch, truncated entry, invalid SPIR-V header, or
changed schema causes recompilation.

Cache writes use a temporary sibling followed by replacement so an interrupted
process cannot leave a valid-looking partial entry.

Cache tests must cover:

- Saving a newly compiled entry.
- Restoring an unchanged entry without invoking DXC.
- Source, include, macro, argument, compiler-version, and schema mismatches.
- Corrupt or truncated cache data.
- Recompilation and atomic replacement after every mismatch.

## Pipeline Migration and Failure Behavior

Replace the hand-written bootstrap shader modules used by the active R5 path
with admitted R4 game shader pairs. Migration proceeds in render order:

1. Position/color diagnostic pipeline.
2. Non-lightmapped and lightmapped deferred world pipelines.
3. Compose pipeline.
4. Loading-screen, UI, and font pipelines required by the smoke run.

An embedded shader may remain only while its owning pipeline has not yet
entered this ordered slice. The slice is not complete while an active
hand-written bootstrap shader remains in the tested R5 frame.

For a migrated shader:

- Missing DXC is an R5 initialization error with the expected library name and
  search location.
- Missing source or include reports every attempted VFS path.
- Compilation failure logs shader identity, stage, normalized arguments,
  macros, and DXC diagnostics.
- Vulkan module or pipeline failure reports the shader/cache identity.
- There is no embedded fallback for a migrated pipeline; success must prove
  the runtime path.

## Validation

Required evidence:

1. Dependency provenance and checksum validation for both official packages.
2. Native Linux test linking `libdxcompiler.so`, compiling representative HLSL,
   and validating the returned SPIR-V structure.
3. MinGW test linking `dxcompiler.lib` and creating DXC compiler interfaces
   under Wine.
4. Unit tests with an in-memory source provider covering include order, missing
   includes, diagnostics, and cache invalidation.
5. Contract tests covering SPIR-V inputs, outputs, descriptors, and fixed R5
   pipeline declarations for every admitted shader pair.
6. MinGW `AnomalyR5.exe` build through `tools/run-heavy --`, maximum four jobs.
7. First smoke run against `_build/runtime/anomaly-smoke/` showing
   archive-backed cache misses and successful DXC compilation.
8. Second smoke run showing cache hits without compilation.
9. Startup prewarm compiles only the declared R5-required pipeline set.
10. Existing R4 and R5 tests remain green.
11. The real detached Anomaly save renders successfully without an active
    hand-written bootstrap shader.

## Explicitly Out of Scope

- Changing R4 compilation.
- Scanning or compiling the entire shader corpus at startup.
- Full R4 shader-corpus compatibility.
- Geometry, hull, domain, or compute stages.
- General-purpose reflection or automatic pipeline synthesis beyond the
  admitted fixed contracts.
- Bindless resources.
- Building DXC/LLVM from source during ordinary engine builds.
- Extracting game archives to compile shaders.
