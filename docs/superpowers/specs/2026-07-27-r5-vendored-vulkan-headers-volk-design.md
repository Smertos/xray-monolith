# R5 Vendored Vulkan Headers and Volk Design

Date: 2026-07-27

## Objective

Make R5 compilation reproducible across native Linux, MinGW cross-compilation,
and MSVC without requiring a machine-wide Vulkan SDK or a target Vulkan loader
import library.

The completed slice vendors a matched Vulkan-Headers and Volk pair, obtains the
Vulkan loader entry point through the existing SDL platform boundary, and
removes R5's direct `Vulkan::Vulkan` linkage. It does not change R5's Vulkan 1.1
runtime capability contract, device-selection policy, swapchain policy, or
resource behavior.

## Current Problem

`xrRenderPC_R5` currently uses `find_package(Vulkan 1.4 REQUIRED GLOBAL)` and
links `Vulkan::Vulkan` publicly. The MinGW build cache has resolved its headers
from another checkout and its Windows loader import library from Wine. The
resulting `AnomalyR5.exe` imports `vulkan-1.dll` before engine startup can report
a structured renderer error.

R5 already embeds its reviewed SPIR-V modules, so ordinary compilation does not
need a Vulkan SDK shader compiler or SPIR-V tool. It needs only compatible API
declarations and a runtime entry-point dispatcher.

## Considered Approaches

### Continue using `find_package(Vulkan)`

This is the smallest source change but preserves host- and sysroot-dependent
header and import-library discovery. It does not meet the reproducibility goal.

### Vendor headers but continue linking the platform loader

This makes source compilation deterministic but leaves MinGW dependent on a
target `vulkan-1` import library and leaves the Windows executable unable to
enter the engine's diagnostic path when the loader is absent.

### Vendor matched Vulkan-Headers and Volk, with SDL loader ownership

This is the selected approach. It makes declarations deterministic, removes
the target loader import-library requirement, preserves SDL as the platform
loader and surface boundary, and keeps ordinary Vulkan calls in R5 source.

## Dependency Pins and Layout

Vendor the matching official SDK tags:

- Vulkan-Headers `vulkan-sdk-1.4.350.0`, commit
  `8864cdc896bbc2a9b6eb36b3218fc9ef57908d77`;
- Volk `vulkan-sdk-1.4.350.0`, commit
  `3ca312a4f38baa63d8006b6905abbeeb89c8087d`.

The repository layout is:

```text
src/3rd party/vulkan-headers/
├── include/vulkan/
├── LICENSES/
└── README.xray.md

src/3rd party/volk/
├── volk.c
├── volk.h
├── LICENSE.md
└── README.xray.md
```

Only release artifacts required to compile R5 are included. Upstream Git
metadata, tests, registry inputs, generators, examples, and CI configuration
are excluded. Each `README.xray.md` records the upstream URL, tag, commit,
included paths, and update procedure.

## Build Integration

Add a small repository CMake module that defines:

- `xray::vulkan_headers`, an interface target exposing the vendored include
  directory as a system include;
- `xray::volk`, a static target compiling the vendored `volk.c` against those
  headers.

`xrRenderPC_R5Core` links these targets instead of `Vulkan::Vulkan` and compiles
with `VK_NO_PROTOTYPES`. The headers target remains a public usage requirement
because `R5VulkanCore.h` currently exposes Vulkan types. Volk remains an R5-only
implementation dependency.

No system-header fallback is enabled by default. A clean R5 configuration must
not call `find_package(Vulkan)`, inspect `VULKAN_SDK`, or discover shader tools.

The existing compile-time Vulkan header floor remains an assertion over the
pinned dependency. Lowering the header floor or hiding Vulkan types behind a
PImpl is a separate change.

## Loader and Dispatch Flow

SDL remains responsible for locating the platform Vulkan loader and for Vulkan
surface operations:

```text
SDL Vulkan window creation
  -> SDL_Vulkan_GetVkGetInstanceProcAddr
  -> VulkanSurfaceProvider supplies PFN_vkGetInstanceProcAddr
  -> volkInitializeCustom
  -> existing R5 instance creation
  -> volkLoadInstance
  -> existing R5 device selection and creation
  -> volkLoadDevice
  -> existing R5 frame/resource code
```

Extend the private R5 `VulkanSurfaceProvider` seam with a loader-entry-point
query. The SDL implementation converts `SDL_Vulkan_GetVkGetInstanceProcAddr()`
to `PFN_vkGetInstanceProcAddr` and reports SDL's error text when it is absent.
The neutral `xrPlatformRuntime` interface remains free of Vulkan headers and
symbols.

`VulkanCore::initialize()` initializes Volk before the first Vulkan global call,
loads instance entry points immediately after successful instance creation,
and loads device entry points immediately after successful device creation.
Initialization remains all-or-nothing.

## Error Handling and Lifetime

- A null SDL loader entry point produces a structured fatal R5 diagnostic.
- Volk initialization through the supplied entry point performs no independent
  loader search and introduces no second loader owner.
- Partial instance or device initialization uses the existing cleanup path.
- Volk's global single-instance/single-device dispatch model matches the
  existing R5 ownership model.
- Renderer shutdown does not unload SDL's Vulkan loader independently.

The implementation must not add R4 fallback behavior or bypass R5 capability
checks.

## Contract Updates

Update R5 source and CMake contract tests so that they require:

- the vendored Vulkan-Headers and Volk targets;
- `VK_NO_PROTOTYPES` for the R5 core;
- SDL-provided loader entry-point acquisition;
- absence of `Vulkan::Vulkan` from the R5 target closure;
- absence of direct Vulkan loader imports from the MinGW executable.

Existing contracts that require `Vulkan::Vulkan` must be revised rather than
retained alongside the new loader path.

## Validation

All configure and build operations use the single heavy-operation lane through
`tools/run-heavy`, at no more than four compiler jobs. Validation proceeds from
fresh build directories or cleared dependency-specific CMake caches so stale
`Vulkan_INCLUDE_DIR` and `Vulkan_LIBRARY` values cannot supply false success.

Acceptance requires:

1. Static provenance and license checks for both vendored snapshots.
2. `git diff --check`.
3. Native Linux R5 configure, focused R5 core tests, and R5 build.
4. MinGW R5 configure, contract tests, and `AnomalyR5.exe` build.
5. PE import inspection proving `AnomalyR5.exe` does not import
   `vulkan-1.dll`.
6. Link-command inspection proving neither R5 target links a Vulkan loader
   library.
7. A disposable Wine R5 startup smoke proving SDL/Volk reaches the existing
   Vulkan initialization path and produces normal R5 diagnostics.

If native MSVC is unavailable on this host, the implementation adds no
unvalidated MSVC-specific claim. The vendored targets must remain compiler- and
platform-neutral.

## Explicit Deferrals

- VMA integration or memory-allocation changes;
- vk-bootstrap integration;
- Vulkan capability-policy changes;
- lowering the Vulkan header floor;
- hiding Vulkan types from `R5VulkanCore.h`;
- shader regeneration or shader-tool acquisition;
- general dependency-management infrastructure.

The stop condition is reproducible header/dispatcher compilation plus verified
removal of direct Vulkan-loader linkage, not broader renderer refactoring.
