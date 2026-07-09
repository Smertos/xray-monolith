# Xray-Monolith Cross-Platform R5 Migration Design

Status: awaiting written-spec review

Date: 2026-07-09

Program index: XRA-66

Branch baseline: `feat/overhaul` at `7bf6b7d1`

## Purpose

Move xray-monolith toward a cross-platform engine without trading away the
working Windows renderer or reducing the requested rendering target:

- keep R4 as the DirectX 11 renderer and behavioral reference on Windows;
- add R5 as a production Vulkan renderer on Windows and Linux;
- reach full effective R4 feature parity in R5, including the shaders and
  permutations required by the canonical Anomaly content snapshot;
- replace remaining platform runtime and input dependencies with SDL3 where
  SDL3 is the correct abstraction;
- put resource access behind an engine-owned, testable resource store and
  overlay VFS, using SDL3 only for portable byte I/O where useful;
- extract deep, independently testable modules so platform, content, and
  renderer changes stop breaking unrelated engine behavior.

The migration is organized as parity-locked vertical slices. A slice is not
complete when a new API can draw something in isolation. It is complete when
the relevant content resolves through the real VFS, its shader graph compiles,
R5 reproduces the R4 behavior, and local evidence passes for the applicable
Windows and Linux lanes.

## Approved Decisions

### Renderer identity

R4 remains the existing Windows DirectX 11 renderer. Vulkan is renderer number
five, R5; it is not an R4 profile or an R4 Vulkan variant.

The canonical R5 names are:

- runtime selector: `renderer_r5`;
- renderer module family and source boundary: `xrRenderPC_R5`;
- first explicit renderer capability contract: `XRAY_R5_V1`.

R5-specific profiles, artifacts, source paths, caches, logs, and Linear work
must use R5 naming. Names such as `r4-vulkan`, `renderer_r4_vulkan`, or a
Vulkan profile named after DX11 are prohibited. R4 may appear in R5 work only
as the parity reference or as the name of shared semantics that genuinely
originated in R4.

### Parity target

“Full R4 parity” means that the complete effective R4 rendering behavior used
by the canonical Anomaly snapshot has an R5 implementation. It includes:

- boot, loading, menu, UI, HUD, and debug overlays;
- level geometry, static and dynamic objects, vegetation, particles, decals,
  portals, visibility, and material behavior;
- lighting, shadowing, sun, ambient, emissive, and reflection behavior;
- sky, clouds, weather, fog, rain, wetness, and time-of-day behavior;
- post-processing, anti-aliasing, tone/color operations, distortion, bloom,
  depth effects, and other reachable R4 passes;
- every shader entry point, include, pass, stage, option, and reachable
  permutation selected by that effective content;
- resource lifetime, resize, fullscreen, minimize/restore, device/swapchain
  recreation, shader caching, and clean shutdown behavior;
- stable frame pacing and resource use within budgets derived from the local
  R4 reference rather than an arbitrary number.

A successful first frame, a playable subset, or base-game-only coverage is not
full parity. Optional mod features are optional only when the frozen content
manifest proves they are unreachable or explicitly classifies them as such.

### Content and licensing premise

`/extra/Games/Anomaly` is the confirmed canonical, read-only content source
for this program. The user approved that source with the revised design; an
exact reproducible snapshot fingerprint is an M0 deliverable, not an unresolved
content choice. Tests and runtime experiments use a disposable smoke copy, normally
`_build/runtime/anomaly-smoke`; the canonical installation is never an output
directory.

The project proceeds on the accepted premise that the relevant GSC engine
source, this community fork, and the mod-facing work may be developed and
distributed under their applicable permissive/open-source terms. Licensing is
not a migration blocker. Implementation still preserves ordinary copyright
notices, license texts, attribution, and source/archive provenance.

Game scripts and the canonical installation's loose `gamedata` remain
unchanged unless a later task explicitly authorizes script changes. For an
Anomaly smoke, the original loose `gamedata` in the smoke root also remains
as-is. When repository `gamedata/` changes must be tested, rebuild
`00_modded_exes_gamedata.db0` from repository `gamedata/` and replace only
`db/mods/00_modded_exes_gamedata.db0` in the disposable smoke root. No other
archive or loose game-data override may be replaced. The canonical source is
never modified.

## Architectural Direction

```text
SDL events ──> PlatformRuntime ──> InputSystem ──> stable engine input
                    │
                    ├──> engine window/display state
                    ├──> explicit DX11 native-handle escape hatch
                    └──> R5 Vulkan surface service

logical asset request
    └──> ResourceStore
            ├──> normalized engine path
            ├──> ordered mount table
            ├──> winning loose/archive entry + provenance
            └──> engine byte stream
                    └──> SDL IOStream adapter where appropriate

render request
    └──> semantic render frontend
            ├──> R4 / DX11 / DXBC on Windows
            └──> R5 / Vulkan / SPIR-V on Windows and Linux
                       └──> ShaderCorpus manifest and cache
```

The shared layer expresses engine and R4 rendering semantics rather than D3D11
objects or Vulkan commands. Backend-specific types remain inside their backend.
SDL3 supplies platform facilities; it does not become the engine architecture,
the overlay policy, or the rendering API.

## Platform-Dependency Completion Denominator

“Replace platform-specific APIs” has a measured denominator. M0 creates a
versioned baseline audit and registry of every production platform dependency,
including direct includes, linked libraries, types, functions, macros, build
conditions, and transitive adapters. The audit combines source/build-graph
inspection with repeatable `rg` or `ast-grep` checks; a search result alone
does not decide whether a dependency is valid.

Every registry entry has exactly one reviewed disposition:

1. **SDL3-owned** — portable window, event, input, display, timing, surface, or
   byte-I/O behavior implemented behind an SDL3 adapter;
2. **engine-owned portable adapter** — portable engine policy or a facility
   SDL3 does not own, implemented behind a platform-neutral contract;
3. **backend-native justified exception** — an API confined to a named backend,
   such as R4's typed Win32 window-handle bridge or R5's Vulkan objects, with
   scope, justification, owner, tests, and review evidence;
4. **removed** — the dependency and production path no longer exist.

The registry records source location or build edge, owning module, current
classification, target classification, rationale, test/evidence link, and
Linear issue. New platform dependencies fail the audit until classified.
Migration completion requires zero unclassified dependencies and zero
backend-native exceptions outside their reviewed boundary. A declining grep
count, a Linux build, or removal of DirectInput alone cannot prove this goal.

## Module Boundaries

### PlatformRuntime

`PlatformRuntime` owns SDL initialization and shutdown, the main window,
event pumping, displays, logical and pixel sizes, high-DPI state, focus,
fullscreen requests and observed state, cursor modes, timing, clipboard and
other portable OS services adopted later, plus renderer surface integration.

Its engine-facing API uses opaque engine handles and intent-level values. It
does not expose `SDL_Window*`, `SDL_Event`, `HWND`, `HMONITOR`, Win32
messages, or Vulkan handles to ordinary engine callers.

Two narrow renderer adapters are deliberate:

- R4 may request a Windows native window handle through a typed, explicit
  escape hatch. Only the DX11 backend and its bootstrap adapter may depend on
  it.
- R5 requests the SDL-required Vulkan instance extensions and a Vulkan surface
  from a Vulkan surface service. Vulkan object ownership after surface creation
  belongs to R5.

Requested and observed window state are distinct because SDL/window-system
transitions may be asynchronous. Platform operations with SDL main-thread
requirements remain on the main thread.

### InputSystem

`InputSystem` consumes translated platform events and input snapshots. It
replaces DirectInput and direct Win32 polling with SDL3 keyboard, mouse,
controller, text-input, focus, capture, confinement, and relative-motion
facilities.

The public contract preserves existing engine and user-visible behavior:

- stable key identities and existing binding/configuration compatibility;
- press, release, repeat, held-state, and frame-edge semantics;
- relative mouse behavior, cursor visibility, confinement, and focus loss;
- text entry separated from physical key identity;
- controller identity, hot-plug, axis normalization, dead zones, and buttons;
- deterministic event ordering and explicit input-state reset on focus loss.

SDL scancodes, keycodes, event structures, and device handles are adapter
details. Compatibility translation is tested from SDL-shaped events into
stable engine input, including legacy DIK-facing consumers during migration.
DirectInput is removed only after those consumers no longer require its device
objects or polling lifecycle.

### ResourceStore and overlay VFS

`ResourceStore` is an engine-owned module. It owns:

- engine aliases and normalized logical paths;
- ordered mount registration;
- loose-directory mounts;
- `.db*` archive indexes and entry metadata;
- winner selection across archives and loose files;
- provenance for the selected source and shadowed candidates;
- compressed and uncompressed reads;
- bounded streaming, buffering, decompression, and integrity checks;
- cache identity and invalidation;
- deterministic enumeration and diagnostics.

SDL3 may implement a low-level file/stream adapter, such as an SDL IOStream
backed byte source. SDL3 does not define aliases, case rules, mount precedence,
archive formats, overlay behavior, decompression, or failure policy.

The VFS is decomposed behind small contracts:

- `IByteSource`: bounded reads, seek/tell where supported, size, and source
  identity;
- `IArchiveIndex`: immutable path-to-entry lookup and entry metadata;
- `IMount`: lookup, enumeration, priority, and provenance;
- `IResourceStore`: normalize, resolve, open, enumerate, and explain;
- decompressor and integrity-verifier interfaces with no global engine state.

Tests use memory byte sources, temporary loose directories, and tiny synthetic
archive fixtures. They do not require a 17 GB game copy and never mutate the
canonical archives.

#### Overlay semantics

Extraction starts with a characterization gate. Tests first freeze current
production behavior for representative `fsgame.ltx` aliases, archives, loose
files, case and separator variants, duplicate names, enumeration, and corrupt
entries. The accepted portable policy is then explicit:

1. Parse `fsgame`/alias declarations in source order, build the alias graph,
   reject cycles or root escapes, and expand the requested alias to concrete
   candidate roots before overlay lookup.
2. Normalize engine keys independently of the host filesystem: convert
   separators to `/`, collapse redundant separators and `.` components,
   reject `..` escapes, and lower-case the lookup key. Engine lookup is
   therefore case-insensitive even on a case-sensitive host.
3. Discover archives and loose entries in bytewise lexical order of their
   normalized relative names instead of relying on host directory traversal
   order. Register candidates with a monotonically increasing ordinal.
4. Later registration wins for the same normalized logical key. Archives are
   registered in their characterized lexical order; the loose `gamedata`
   mount is registered after archives and therefore overrides archive entries.
5. A case-fold or duplicate collision within one source is ordered by the same
   normalized-name, original-name, and registration-ordinal tuple; the later
   tuple wins. It is reported in provenance rather than hidden.
6. Enumeration emits one winning entry per normalized logical key in ascending
   normalized-key order. Diagnostic enumeration may additionally emit all
   shadowed candidates in descending precedence order.

Characterization fixtures must prove that these rules match the baseline
before extraction changes production behavior. If the existing engine differs,
the discrepancy is documented and the implementation stops for design approval
rather than silently “fixing” precedence. Any later deliberate policy change
also requires design approval, updated fixtures, a content-impact report, and
a versioned policy/cache identity.

The ordered mount table selects exactly one winning candidate. Resolution
returns both the logical asset and a provenance record containing alias
expansion, normalized key, mount identity, registration order,
physical/archive source, archive entry, compression information, winning
reason, and shadowed candidates.

If the winning entry is corrupt, truncated, unreadable, fails decompression, or
fails integrity validation, the operation fails with that provenance. It must
not silently fall through to an older archive or loose file. A fallback is
allowed only when a specific asset policy declares it, the parity manifest
records it, and a test proves the intended behavior.

### ShaderCorpus

`ShaderCorpus` converts the effective R4 shader namespace into an auditable
input for both renderer backends. Its manifest records:

- normalized logical shader path and winning source provenance;
- shadowed variants;
- entry point, stage, pass, render feature, includes, and include graph;
- defines, options, and reachable permutations;
- canonical source and all transitive source hashes;
- expected resource bindings and layout/reflection data;
- compiler, compiler version, target, flags, and output hash;
- R4 DXBC status, R5 SPIR-V status, and validation results.

The corpus is discovered through `ResourceStore`, not by inspecting only the
repository's loose `gamedata/`. Read-only archive indexing can inventory the
canonical snapshot without rewriting it. Any extraction needed for review or
porting goes to a fingerprinted disposable workspace.

Existing HLSL is the canonical shader source wherever practical. R4 continues
to compile it to DXBC with the established D3D path. R5 compiles it to SPIR-V
through a pinned DXC toolchain if the bounded compatibility spike succeeds.
The spike must exercise representative vertex, pixel, geometry, compute, macro
heavy, include-heavy, and binding-sensitive shaders. It succeeds only when:

- every spike shader compiles reproducibly;
- `spirv-val` accepts the outputs;
- reflection matches the proposed R5 descriptor/push-constant layout;
- representative output renders correctly on the RTX 3050M;
- source changes do not break the R4/DXBC path.

“Shared source succeeds” means that R4 and R5 retain one shader algorithm.
Generated binding metadata, generated entry-point wrappers, mechanical syntax
adaptation, annotations, compatibility macros, and compiler-specific include
adapters are allowed when their generation is reproducible and tested. A
different lighting, material, sampling, control-flow, or pass algorithm is not
a shared-source success merely because a generator emits it.

Failures are classified by language construct, compiler behavior, binding
model, or semantic mismatch. If representative spike cases require algorithmic
forks or expose a systematic incompatibility, the DXC/SPIR-V toolchain track
stops. It records the failing corpus and minimal reproducers, evaluates revised
source/compiler/layout strategies, updates the architectural trade-offs, and
requires design reapproval before toolchain implementation resumes. It must not
quietly convert the spike into a broad R5 shader fork.

When the spike otherwise succeeds, a separate R5 shader source is permitted
only for an individually proven irreducible pass. Each exception requires
explicit approval, one manifest entry linking the R4 and R5 sources, a named
owner/rationale, semantic and visual parity tests, and cache/provenance
coverage. Wholesale or untracked shader forks are prohibited.

### Semantic render frontend

The render frontend owns high-level concepts shared by R4 and R5: frame/view
inputs, material and pass identity, geometry and draw packets, render-state
descriptions, resource descriptions, synchronization intent, and feature
selection. It must not expose D3D11 device/context/resource interfaces or
Vulkan handles.

Extraction is incremental. A vertical slice first captures the existing R4
semantics in a testable contract, keeps R4 rendering through an R4 adapter, and
then implements the same contract in R5. This avoids a speculative rewrite of
the entire renderer before any parity evidence exists.

State translation, format selection, binding layout derivation, render-graph
ordering, shader-key construction, and cache-key construction are pure or
isolated units wherever possible. Their tests use value objects and recorded
fixtures rather than a live GPU.

### R4 backend

R4 remains the Windows DX11 reference and a regression gate throughout the
migration. It keeps DXBC and its D3D11 implementation. Shared-seam extraction
must not change R4 output or behavior without explicit parity evidence.

R4 is allowed to use the native-window escape hatch on Windows. That exception
does not authorize `HWND`, DirectInput, or D3D types in shared engine modules.
R4 is not required to run natively on Linux.

### R5 backend

`xrRenderPC_R5` owns Vulkan instance/device selection, queues, surfaces,
swapchains, synchronization, command recording, descriptor/pipeline layouts,
resource allocation, pipeline and shader caches, debug/validation integration,
and Vulkan-specific diagnostics.

R5 targets Vulkan on both Windows and Linux through the same backend. Platform
differences stop at the SDL surface and loader boundary. Device selection is
capability driven; `XRAY_R5_V1` names the first explicit required feature,
format, limit, and extension contract rather than assuming that every Vulkan
device behaves like the development GPU.

R5 must implement full R4 semantics, not translate D3D11 calls one-for-one.
The implementation may share shader and render-semantic code with R4, but it
must not depend on a D3D11 compatibility layer.

## Error and Diagnostic Contract

Errors are structured and retain their causal chain. At minimum they identify:

- subsystem and operation;
- logical asset, shader, pass, or renderer object;
- selected mount/archive source and mount order when resources are involved;
- shader entry point, permutation, compiler, and target when shaders are
  involved;
- renderer, GPU, driver, Vulkan capability contract, and relevant object state
  when R5 is involved;
- underlying SDL, OS, archive, compiler, or Vulkan error.

Initialization and mutation are transactional where practical. Partial SDL,
input-device, mount, shader-cache, Vulkan-device, or swapchain creation is
unwound in reverse ownership order. A recoverable swapchain event is handled
explicitly; missing assets, corrupt winners, incompatible shaders, unsupported
required capabilities, and unexplained renderer substitutions fail loudly.

There is no silent fallback:

- no corrupt-overlay fallback to an older resource;
- no missing R5 shader fallback to a different pass or R4 binary;
- no Vulkan failure fallback to R4 while still reporting `renderer_r5`;
- no device or feature downgrade outside the declared `XRAY_R5_V1`
  capability and manifest policy;
- no stale shader-cache entry accepted when an input to its key changed.

## Cache Identity

Resource and shader caches are reproducible and explainable. A shader cache key
includes all source and transitive include hashes, defines, permutation
options, compiler identity/version, flags, target environment, capability
contract, binding-layout policy, and backend. Resource caches include logical
path, winning provenance, source fingerprint, transformation/decompression
policy, and implementation version.

Cache hits and misses are diagnosable. A cache artifact from R4, another R5
capability contract, another compiler version, or another effective content
snapshot cannot be mistaken for a valid R5 artifact.

## Local Validation Strategy

Validation is local for the current milestone. CI is not a requirement for this
program unless the user later adds it. The primary development and
local-candidate GPU is this machine's NVIDIA RTX 3050M. An AMD Radeon RX590 run
may be requested from a friend only after a candidate passes locally on the RTX
3050M; it is optional external smoke evidence, not a current gate.

The required local lanes are:

1. native Linux module tests;
2. MinGW R4/DX11 build;
3. MinGW R5/Vulkan build;
4. native Linux R5/Vulkan build;
5. R4 execution through Wine/DXVK as the local behavioral and visual reference;
6. Windows R5 execution through Wine/winevulkan;
7. native Linux R5 execution on the RTX 3050M.

Evidence is labelled precisely:

- native Linux R5 on NVIDIA is locally proven when its gates pass;
- a MinGW PE proves Windows build/ABI/import shape;
- R4 under Wine/DXVK is a local R4 reference, not native-Windows DX11 proof;
- R5 under Wine/winevulkan is a Windows-binary compatibility run, not proof of
  native-Windows loader, WSI, or driver behavior;
- AMD, Intel, other drivers, native Windows, MSVC, and CI coverage remain
  deferred until those environments become available.

The **RTX 3050M local candidate** and **ultimate program completion** are
different gates:

- The current local-candidate milestone requires the native Linux R5,
  MinGW/Wine R5, and R4 Wine/DXVK evidence listed here. It may be described only
  as local NVIDIA/Wine-qualified.
- Ultimate R5 completion retains the production Windows-and-Linux target and
  full effective R4 parity. It additionally requires later native-Windows
  Vulkan qualification on a real Windows environment. Wine/winevulkan never
  satisfies that gate.

Native-Windows qualification is deferred because the environment is not
currently available; it is not removed from the final target. CI is not part of
either gate.

### Reproducible parity runs

Each comparison uses:

- the same Git revision and artifact hashes;
- the same fingerprinted Anomaly content snapshot;
- the same settings, resolution, seed, save, time, weather, and camera path;
- a cold/warm shader-cache classification;
- the same scripted scenario and capture points;
- backend, GPU, driver, Vulkan, DXVK/winevulkan, Wine, compiler, and tool
  versions recorded with the evidence.

Required evidence grows by milestone:

- module unit/contract test output and fixture hashes;
- build logs, exit codes, artifact hashes, `file` identity, and import tables;
- shader numerator/denominator coverage, compile logs, SPIR-V validation, and
  reflection/layout checks;
- engine logs, Vulkan validation output, screenshots, semantic probes, and
  representative RenderDoc captures;
- automated image-difference metrics with reviewed tolerances;
- frame-time data, peak process memory, VRAM use, cache behavior, and stability
  run duration/count;
- clean startup/shutdown, level transitions, save/load, focus/input, resize,
  fullscreen, minimize/restore, and swapchain recreation.

Performance budgets are established from recorded local R4/DXVK and early R5
baselines. A budget is approved and stored with the relevant Linear milestone
before it becomes a pass/fail gate.

## Heavy-Operation Governor

M0 delivers one repository launcher for every resource-intensive command. The
outer launcher places the requested command and all descendants in a transient
cgroup-v2 scope created with:

```text
systemd-run --user --scope --collect --wait --pipe --expand-environment=no
  --property=CPUQuota=400%
  --property=MemoryMax=6G
  --property=MemorySwapMax=0
  --property=TasksMax=512
  --property=CPUAccounting=yes
  --property=MemoryAccounting=yes
  --property=IOAccounting=yes
  --property=TasksAccounting=yes
```

The options above are an argument layout, not a shell snippet. The launcher
passes the inner supervisor and command as a direct argv vector; it never
constructs `sh -c`, re-parses quoting, expands variables, or evaluates caller
text. `--expand-environment=no` prevents systemd from expanding command
arguments. Standard input/output/error remain attached through the launcher.

The inner supervisor runs inside the created scope. Before starting the command
it:

1. verifies the effective cgroup-v2 path and the CPU, memory, swap, and task
   limits;
2. sets and verifies `memory.oom.group=1` so an OOM kills the contained
   operation as a unit instead of leaving descendants behind;
3. applies the operation-class admission and lock rules below;
4. writes a start record, launches the direct argv, waits/reaps the process
   tree, captures cgroup accounting, writes the terminal record, and releases
   the lease.

The outer launcher returns the child's exact numeric exit status. If the child
terminates from signal N, the supervisor and outer launcher terminate with the
same signal N after recording it; they do not flatten it into success or a
generic error. Cancellation targets the entire scope.

### Admission classes and serialization

The launcher recognizes these exclusive classes:

- `build`;
- `archive-unpack`;
- `archive-pack`;
- `archive-rewrite`;
- `shader-bulk`;
- `exclusive-other`.

Every build, every `.db*` unpack/pack/rewrite, and every bulk shader-corpus
compile must use its named class. A missing or unknown class defaults to
`exclusive-other`; it never becomes concurrent by accident.

Exclusive classes acquire one non-blocking `flock` whose path is derived from
the absolute `git rev-parse --git-common-dir`:
`<git-common-dir>/xray-heavy-operation.lock`. The lock is acquired by the
inner supervisor after it enters the cgroup scope, is shared by all linked
worktrees, and is held until the operation and descendants are reaped. Lock
contention fails immediately with exit status 75 and does not start the
requested command.

The only lock-free resource-intensive class is `inspect-readonly`. It still
runs inside the same cgroup envelope. Admission requires the exact tool and
mode to appear in a versioned non-mutating-command registry; permitted work is
limited to indexing, listing, fingerprinting, or manifest inspection that does
not extract, rewrite, repair, cache into the content tree, or create archive
outputs. A command with ambiguous flags, an unregistered tool/mode, or any
write capability is serialized as `exclusive-other`. Normal lightweight
source inspection need not use this launcher.

These rules produce the required invariants:

- at most one build runs at a time;
- a build never overlaps an archive unpack, pack, or rewrite;
- archive mutation operations never overlap each other;
- bulk shader compilation never overlaps a build or archive mutation;
- every build explicitly uses at most two compiler jobs through `-j2`,
  `--parallel 2`, or the tool's equivalent;
- archive and bulk shader tools use at most two workers and default to one when
  peak memory is not yet bounded.

### Nested invocation

The launcher exports an operation identifier, verified scope identity, class,
and inherited lock descriptor to descendants. A nested invocation first proves
that its process is still in that scope and that the inherited descriptor
refers to the Git-common-dir lock:

- a nested exclusive operation reuses the parent's held exclusive lease rather
  than deadlocking on itself;
- an `inspect-readonly` parent that invokes exclusive work acquires the lease
  inside the existing scope before that child starts;
- nested read-only work remains in the parent's scope and cannot relax limits;
- a forged, stale, inconsistent, or broader nested context fails closed before
  executing;
- no nested invocation creates an unbounded sibling scope.

### Failure policy

The launcher probes the user systemd manager, unified cgroup v2, the CPU,
memory, memory-swap, and pids controllers, accounting, scope creation, and
writability/effectiveness of `memory.oom.group`. If any required facility or
configured limit is unavailable, the operation fails before its command runs.
There is no direct/uncontained fallback. If the scope starts but verification
fails, the supervisor terminates the scope and records the failure.

Codex, T3, and subagent processes themselves remain outside this cgroup. Only
process trees launched through the repository governor are contained. This
design limits expensive tools without pretending to limit the orchestrators.

### JSONL evidence

The launcher appends single-write JSONL records to
`<git-common-dir>/xray-heavy-operations.jsonl` so linked worktrees share one
audit trail. Records contain:

- schema version, operation ID, parent operation ID, nested flag, admission
  class, and exact argv array;
- working directory, repository root, Git common directory, revision, dirty
  state, caller PID, supervisor PID, child PID, scope unit, and cgroup path;
- configured and verified effective CPU, memory, swap, task, accounting, and
  `memory.oom.group` values;
- lock path, acquisition/reuse result, and contention status;
- monotonic and wall-clock start/end timestamps;
- exact exit status or terminating signal;
- CPU time/throttling, memory current/peak/events, OOM/OOM-kill counts, task
  peak, and available I/O accounting;
- launcher/configuration errors and whether the command started.

A start record without a terminal record is an interrupted operation and fails
the evidence gate until reconciled. Bypassed or unlogged operations cannot
count as acceptance evidence.

### Governor acceptance tests

M0 is not complete until automated tests prove:

1. the effective scope exposes `CPUQuota=400%`, `MemoryMax=6G`,
   `MemorySwapMax=0`, `TasksMax=512`, accounting, and
   `memory.oom.group=1`;
2. child, grandchild, thread, and daemonizing descendants remain in the same
   bounded cgroup and are reaped with the scope;
3. a second exclusive invocation fails fast with status 75 and never executes
   while the first holds the Git-common-dir lease;
4. builds, every archive mutation class, and `shader-bulk` contend on that
   same lease across linked worktrees;
5. ordinary exits and child termination by representative signals propagate
   exactly while the JSONL terminal record preserves status/signal;
6. nested calls reuse or acquire the lease as specified, cannot loosen limits,
   and reject stale/forged context;
7. test-only lower limits, which may tighten but never raise production caps,
   demonstrate CPU throttling and whole-group OOM termination without escaped
   descendants;
8. arguments containing whitespace, empty strings, quotes, glob characters,
   dollar signs, semicolons, and newlines arrive byte-for-byte without shell
   interpretation;
9. each success, contention, configuration failure, normal exit, signal, and
   OOM produces the required valid JSONL evidence;
10. unavailable user systemd, missing controllers, ineffective limits, or an
    unwritable `memory.oom.group` fails closed before the payload executes.

Agents use this governor rather than conversational coordination. A command
that bypasses the cgroup or lease cannot satisfy a validation gate.

## Test Architecture

The test pyramid is intentionally GPU-light at the bottom.

### Unit tests

- path normalization, aliases, case policy, and traversal rejection;
- mount ordering, overlay winner selection, provenance, enumeration, and
  no-silent-fallback behavior;
- compressed/uncompressed entry reads, bounds, truncation, corruption, and
  integrity failures using tiny synthetic fixtures;
- SDL byte-source adapter behavior through contract tests;
- SDL event-to-engine input translation, held/edge state, focus reset, mouse
  modes, text input, and controller normalization;
- shader include graphs, permutation expansion, manifest completeness, cache
  keys, and reflection-layout checks;
- format, render state, binding, and synchronization-intent translation;
- capability-contract evaluation and deterministic device ranking.

### Integration tests

- disposable loose and archive mounts resolving the same logical paths;
- ResourceStore reads through actual archive/decompression implementations;
- shader inventory and compilation against a small representative corpus;
- headless or minimal Vulkan device/resource/pipeline tests where the driver
  supports them;
- cross-built Windows module tests under Wine where practical;
- SDL window/input/surface lifecycle smoke tests.

### Scenario and parity tests

Scenario tests exercise the real disposable Anomaly smoke root. They are
introduced slice by slice: boot/menu/UI, level geometry/materials,
lighting/shadows, weather/sky, post-processing, HUD, and advanced effects.
Each slice has semantic probes plus visual evidence across R4 Wine/DXVK,
Windows R5 Wine/winevulkan, and native Linux R5 when that lane is applicable.

Visual similarity alone cannot hide a semantic failure, missing shader,
validation error, corrupt resource, or fallback. Conversely, pixel identity is
not assumed where APIs differ; reviewed tolerances are tied to an explained
effect and backed by semantic probes.

## Delivery Phases

Work proceeds through the following gated milestones. Later investigation may
start early, but a milestone cannot be reported complete without its evidence.

### Phase 0: baseline and governance

- fingerprint Git and the confirmed canonical Anomaly snapshot, plus
  toolchains, Wine/DXVK, winevulkan, Vulkan loader/driver, and RTX 3050M;
- implement and pass every cgroup-launcher/governor acceptance test;
- create the platform-dependency baseline registry and classification checks;
- define the evidence-bundle index and Linear gate fields;
- capture reproducible R4 Wine/DXVK reference scenarios.

### Early cross-track R5 slice

The program does not wait for three horizontal rewrites before integrating R5.
The first issues across phases 1–4 jointly deliver an early end-to-end tracer:

```text
renderer_r5 selection
  -> SDL PlatformRuntime window and Vulkan surface
  -> real ResourceStore winner with provenance
  -> manifest-tracked canonical shader compiled to SPIR-V
  -> semantic frontend packet
  -> R5 pipeline, draw, present, capture, and clean shutdown
```

The slice uses a small real boot/menu UI path from the fingerprinted smoke
content, not a hard-coded triangle or a bypass loader. It runs first on native
Linux/RTX 3050M and then as the MinGW R5 binary through Wine/winevulkan. It is
integration evidence, not a parity claim. Subsequent enabling work must keep
this slice green.

### Phase 1: bounded PlatformRuntime and InputSystem enabling track

- finish neutral PlatformRuntime extraction around the landed SDL3 window work;
- replace DirectInput and remaining ordinary Win32 runtime/input calls with
  InputSystem and SDL3 adapters;
- preserve R4's typed native-window escape hatch;
- add platform/input unit and lifecycle tests;
- classify every touched platform dependency in the M0 registry.

This track exits at the two M1 milestones. It owns platform/input behavior and
the minimum R5 surface path only; it does not absorb renderer policy, VFS
policy, or unrelated OS modernization.

### Phase 2: bounded ResourceStore and overlay-VFS enabling track

- characterize and freeze normalization, alias expansion, lexical registration,
  loose-after-archive precedence, enumeration, provenance, and failure policy;
- extract archive index, mount, byte-source, decompression, and integrity seams;
- add SDL byte I/O adapter and synthetic-fixture test suite;
- route every production resource consumer through ResourceStore and retire
  bypass paths, except named reviewed exemptions;
- fingerprint the effective canonical content namespace.

A ResourceStore exemption records the exact consumer/path, owner, justification,
risk, tests, approved reviewer, and removal or permanent-review issue in Linear.
Unlisted bypasses fail the milestone. This track exits at the two M2 milestones
and does not turn into a general gameplay/content rewrite.

### Phase 3: bounded ShaderCorpus and SPIR-V enabling track

- produce the complete effective R4 shader/pass/permutation manifest;
- run and decide the bounded canonical-HLSL-to-DXC/SPIR-V spike;
- pin compiler, validation, reflection, binding, and cache policies;
- define `XRAY_R5_V1` from measured needs and RTX 3050M support;
- reach zero unexplained missing or substituted shaders.

The representative spike's stop/re-design/reapproval branch is a hard gate.
This track exits at the M3 corpus and M4 reproducible-SPIR-V milestones; it does
not defer integration until every shader is ported, because the early R5 slice
must already exercise the real path.

### Phase 4: R5 core vertical slices

- expand the thin `xrRenderPC_R5` and semantic frontend established by the
  early tracer into production-owned seams;
- bring up instance/device, SDL surface, swapchain, commands, memory,
  synchronization, descriptors, pipelines, and diagnostics;
- deliver first frame, then boot/menu/UI and level geometry/material slices;
- validate resize, fullscreen, minimize/restore, recreation, and shutdown on
  native Linux and the Windows PE through Wine/winevulkan.

### Phase 5: full parity

- deliver lighting/shadows, weather/sky, post-processing, HUD, particles, and
  all remaining manifest features as end-to-end slices;
- close shader and semantic coverage to the manifest denominator;
- run fixed visual, stability, memory, cache, and performance scenarios;
- keep R4/DX11 green as the Windows reference.

### Phase 6: local production candidate

- perform a clean sequential `-j2` build of the MinGW R4, MinGW R5, and Linux
  R5 lanes under the governor;
- rerun module, shader, lifecycle, parity, stability, and performance gates;
- publish one indexed local evidence bundle attached to the Linear projects;
- optionally send the passing artifact and scenario to the RX590 tester.

This phase completes only the **M7 — R5 local production candidate hardened**
milestone.

### Phase 7: ultimate native-Windows production qualification

- execute the production R5 binary on a real Windows installation;
- validate the native Vulkan loader, SDL Windows WSI path, NVIDIA Windows
  driver behavior, lifecycle, parity scenarios, stability, and performance;
- attach native evidence distinct from the Wine/winevulkan bundle;
- close **M7 — Native-Windows production qualification** only from that
  evidence.

Additional GPU vendors, packaging, and a broader release matrix may follow
without weakening the R5 architecture or relabelling Wine evidence. CI remains
optional and is not a completion requirement.

## Linear Organization

Linear is the sole surface for program status. There is no separate dashboard.
XRA-66 remains the program index and links decisions, projects, blocker edges,
and evidence.

The XRAY team uses Linear projects as reviewable epics. Their exact
project-to-milestone map is:

1. **xray-monolith Local Validation & Heavy-Operation Safety**
   - **M0 — Heavy-operation safety gate**
   - **M0 — Reproducible local validation baseline**
2. **xray-monolith SDL3 Platform Runtime & Input**
   - **M1 — SDL3 input behavior parity**
   - **M1 — PlatformRuntime boundary complete**
3. **xray-monolith ResourceStore & Overlay VFS**
   - **M2 — Overlay semantics locked and testable**
   - **M2 — ResourceStore adoption proven**
4. **xray-monolith R5 Shader Corpus & SPIR-V Toolchain**
   - **M3 — Effective R4 shader corpus manifest**
   - **M4 — Reproducible SPIR-V contract and coverage**
5. **xray-monolith R5 Vulkan Renderer Core**
   - **M5 — R5 Vulkan lifecycle on Linux and Windows**
   - **M5 — R5 core vertical slices pass**
6. **xray-monolith R5 Full R4 Parity & Production Hardening**
   - **M6 — Full effective R4 parity candidate proven**
   - **M7 — R5 local production candidate hardened**
   - **M7 — Native-Windows production qualification**

Each project contains prioritized, independently reviewable issues. A large
issue is decomposed into subissues, and dependencies are recorded as blocker
edges. Existing Architecture Readiness and CMake/Ninja work is linked as
upstream evidence or dependency instead of duplicated.

Project and milestone status is gate based:

- green means the named acceptance evidence is attached and current for the
  recorded revision/content fingerprint;
- in progress means implementation or evidence is incomplete;
- blocked names the exact unmet dependency or human decision;
- stale or missing evidence cannot appear green;
- code merged without its required validation does not complete a gate.

Each issue records its priority, scope, exact commands, heavy-operation lease
requirements, expected evidence, artifact/content fingerprint, and rollback or
diagnostic path. Linear descriptions hold the plan and acceptance contract;
large generated logs, captures, manifests, and screenshots remain local
artifacts referenced by a stable evidence index.

## Assumptions

- The current SDL3 window work is the starting point, not proof that platform
  migration or DirectInput replacement is complete.
- R4 is sufficiently representative to serve as the behavior reference while
  shared seams are extracted.
- `/extra/Games/Anomaly` is available read-only and one disposable smoke copy
  is acceptable.
- The RTX 3050M and installed NVIDIA Vulkan driver are the only mandatory GPU
  environment for current iteration.
- MinGW, Wine/DXVK, and Wine/winevulkan evidence is useful when labelled by what
  it actually proves.
- SDL3 is suitable for portable window, event, input, surface, and low-level
  byte-I/O adapters; engine policy remains engine owned.
- Tests may introduce small synthetic fixtures and test-only adapters without
  distributing canonical game archives.

## Out of Scope for the Current Local Program

- a standalone dashboard;
- CI configuration or a mandatory remote build matrix;
- mandatory AMD, Intel, or other-GPU acceptance;
- mandatory RX590 testing before a local NVIDIA candidate passes;
- claiming Wine/DXVK as native-Windows DX11 validation;
- claiming Wine/winevulkan as native-Windows Vulkan validation;
- removing or replacing R4/DX11;
- making DX11 native on Linux;
- using SDL's 2D renderer as the engine renderer;
- delegating VFS/overlay semantics to SDL;
- changing game scripts or mutating the canonical Anomaly installation;
- a commercial licensing review or treating accepted open-source distribution
  as a blocker;
- unrelated renderer, gameplay, or content rewrites.

These exclusions constrain current validation and implementation work; they do
not remove Windows and Linux production support or full R4 parity from the
overall R5 destination.

## Principal Risks and Mitigations

### Effective shader corpus is larger than loose files imply

Mitigation: inventory through the real ordered ResourceStore, record winners
and shadowed sources, and track coverage against a fingerprinted denominator.

### HLSL semantics or bindings do not translate cleanly to SPIR-V

Mitigation: use the bounded DXC spike, reflection tests, semantic state tests,
and representative rendering before committing the corpus. Permit only
documented per-pass R5 source divergence when shared-source fixes are proven
impractical.

### D3D11 assumptions leak into shared code

Mitigation: extract semantic value contracts slice by slice, enforce backend
type boundaries, and keep R4 running through an adapter at every step.

### SDL input differs subtly from DirectInput

Mitigation: record existing key/mouse/focus behavior, preserve configuration
identities, add translation/edge-state tests, and gate removal of DirectInput
on scenario evidence.

### Overlay precedence or corruption handling changes game behavior

Mitigation: lock the precedence and failure contract with synthetic fixtures,
provenance diagnostics, canonical manifest comparison, and no silent fallback.

### Local NVIDIA and Wine evidence hides portability defects

Mitigation: make the capability contract explicit, avoid NVIDIA-specific
shared paths, label evidence precisely, and keep native Windows and additional
vendors as visible future qualification work. Optional RX590 smoke begins only
after the local candidate is stable.

### Long operations contend for CPU, RAM, or content state

Mitigation: require the shared heavy-operation lease, cap builds at two jobs,
bound archive/shader workers, retain operation logs, and reject bypassed runs
as acceptance evidence.

## Acceptance Evidence

The program reaches the requested destination only when every row below is
proven by current evidence; absence of a failure is not proof.

| Requirement | Authoritative evidence |
| --- | --- |
| SDL3 replaces remaining ordinary platform runtime APIs | Versioned dependency registry has zero unclassified entries; each dependency is SDL3-owned, engine-owned portable, a reviewed backend-native exception, or removed; boundary tests and lifecycle scenarios pass |
| SDL3 replaces DirectInput | No DirectInput device lifecycle in production input paths; binding, keyboard, mouse, text, controller, focus, and relative-mode tests plus real smoke evidence |
| Resource loading is portable and testable | Every production consumer uses ResourceStore except named reviewed exemptions with owner, rationale, tests, and a follow-up decision; SDL byte adapter contract tests pass; platform APIs do not define VFS policy |
| Archive plus loose overlay VFS is correct | Characterization plus synthetic/canonical evidence freezes lower/case-insensitive normalization, alias order, lexical registration, later-wins and loose-after-archives precedence, collisions, enumeration, provenance, decompression, integrity, and no-silent-fallback behavior |
| R4/DX11 remains the Windows reference | Sequential MinGW R4 build passes and the labelled Wine/DXVK scenarios remain behaviorally stable while shared seams change |
| R5 local candidate is Vulkan on Windows and Linux targets | `renderer_r5`, `xrRenderPC_R5`, and `XRAY_R5_V1` select the same Vulkan backend; MinGW PE imports/ABI and Wine/winevulkan execution pass; native Linux Vulkan execution passes; evidence is labelled local NVIDIA/Wine-qualified |
| R5 ultimate Windows-and-Linux production target is qualified | Local candidate gates remain green and a later real-Windows run proves native Vulkan loader, SDL WSI, driver, lifecycle, parity, stability, and performance behavior; Wine is not substituted |
| R5 reaches full effective R4 parity | Fingerprinted manifest has complete shader/pass/permutation numerator and denominator; every vertical slice has semantic, visual, lifecycle, stability, memory, cache, and performance evidence |
| Required shader assets are ported reproducibly | Canonical-source provenance, pinned compilers/options, include hashes, SPIR-V hashes, `spirv-val`, reflection/layout checks, and zero unexplained substitutions |
| Modules resist future breakage | Platform, input, ResourceStore/VFS, shader-manifest, state/layout, cache, and capability contracts have deterministic unit/contract tests and small fixtures |
| Resource limits are enforced | Cgroup launcher acceptance suite proves exact caps, descendant containment, OOM grouping, argv/status/signal fidelity, nesting, contention status 75, fail-closed behavior, and JSONL accounting; logs show all required commands used it and builds used at most two jobs |
| Work is reviewable | All work is prioritized in the six XRAY Linear project epics with blocker edges and gate evidence; stale/missing evidence is not green |

For the current local production-candidate milestone, the evidence bundle must
include:

- Git revision and canonical Anomaly fingerprint;
- host, RTX 3050M, driver, Vulkan, compiler, DXC, Wine, DXVK, and winevulkan
  identities;
- governor operation log;
- sequential R4 MinGW, R5 MinGW, and R5 Linux build logs and artifact hashes;
- module and integration test results with fixture hashes;
- complete ShaderCorpus manifest, coverage report, compiler logs, validation,
  and reflection results;
- R4 Wine/DXVK, R5 Wine/winevulkan, and native Linux R5 scenario evidence;
- screenshots/diffs, semantic probes, representative captures, validation
  output, performance/memory data, and stability results;
- an evidence index linked from the owning Linear projects.

The local candidate must be described as local NVIDIA/Wine-qualified. Full
native-Windows production qualification remains unproven until the separate M7
native-Windows milestone has real-Windows evidence, even though the R5 design
and Windows binary are production-targeted.

## Definition of Done for This Design

This design is awaiting the user's written-spec review. It becomes approved for
implementation planning only after the user reviews the committed document and
accepts it (or requested amendments are applied and re-reviewed). XRA-66 and the
six XRAY projects then reference the approved revision, and implementation
planning decomposes each phase into prioritized issues with blocker edges and
validation gates.

The migration itself is not complete until the acceptance table is satisfied.
Planning, a passing unit-test subset, a first Vulkan frame, or a local Linux
renderer alone cannot close the program.
