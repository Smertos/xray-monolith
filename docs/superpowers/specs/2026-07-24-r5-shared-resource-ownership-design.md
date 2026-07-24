# R5 Shared Resource Ownership Design

Date: 2026-07-24

## Objective

Make R5 load the canonical Anomaly save with prefetch enabled and every
successfully decoded requested mesh and texture available, without artificial
texture residency limits or out-of-memory failure.

The implementation should reproduce the resource-sharing properties that let
R4 load the same content:

- source level vertex and index buffers are uploaded once;
- level visuals retain ranges into those buffers;
- model instances share immutable geometry and material resources;
- textures are canonicalized globally and uploaded once per identity.

## Current Failure

R5 currently converts every distinct `OGF_GCONTAINER` slice into an independent
mesh. The canonical level contains approximately 4,665 unique slices. Each
mesh owns a vertex buffer allocation, an index buffer allocation, and a
persistent CPU index copy. Temporary staging allocations are added during
upload.

R4 instead uploads each `level.geom` vertex and index buffer once. Each visual
retains the relevant buffer identifiers, base offsets, and counts.

R5 texture requests are already canonicalized by identity, but admission is
artificially limited to 32 world textures and 96 sampled images globally.
Rejected textures use fallback materials.

## Architecture

### Shared level geometry

Introduce level-owned GPU geometry records:

- one converted GPU vertex buffer for each supported source level vertex
  buffer;
- one GPU index buffer for each source level index buffer;
- ownership tied to the current loaded level generation;
- bulk destruction after all level visuals have released their records.

An `OGF_GCONTAINER` visual stores shared backing handles plus:

- first vertex;
- vertex count;
- first index;
- index count.

It does not create or own another Vulkan buffer pair.

Embedded or standalone OGF geometry remains independently allocated because it
does not refer to the shared level containers.

### Common world vertex representation

Shared level vertex buffers use a position-and-texcoord representation accepted
by the world draw path.

Fallback color is material/draw state, not baked into every vertex. Textured
and fallback-material visuals can therefore share the same geometry backing.

Unsupported source declarations fail with a precise declaration and buffer
diagnostic. They do not silently allocate a second per-slice representation.

### Canonical sampled images

Retain the existing canonical texture-name cache and material cache:

- one decode and one sampled image per canonical supported texture;
- cache hits share the existing record;
- decode and upload failures are recorded against the canonical identity.

Remove both the 32-world and 96-global admission limits. No visibility,
importance, or file-order selection replaces them.

### Vulkan allocation policy

The first implementation mirrors R4's ownership topology before introducing a
general allocator. Shared level buffers remove the demonstrated multiplicative
allocation source.

If the uncapped canonical run then fails specifically because of Vulkan memory
allocation count, alignment waste, fragmentation, or device budget, a
device-memory suballocator becomes the next evidence-driven layer. Texture
selection or an artificial fixed residency count is not an acceptable fallback.

## Lifetime and Failure Handling

- Level geometry backing is created before visuals resolve their slices.
- Partial level-buffer upload destroys only resources created by that attempt.
- Visual records use shared immutable ownership and cannot outlive the renderer
  owner token or level generation.
- Level unload destroys visuals first, then releases shared level backing in
  bulk after the device is no longer using it.
- No per-slice destruction path calls `vkDeviceWaitIdle`.
- Renderer shutdown remains safe after partial initialization or partial level
  loading.

## Instrumentation

Emit concise summaries rather than per-resource heap scans:

- source level VB/IB count and uploaded bytes;
- level visual slice count and shared-buffer cache hits;
- standalone mesh count and bytes;
- world/UI texture requests, cache hits, successful uploads, decode failures,
  and Vulkan upload failures;
- sampled image count and accounted bytes;
- staging peak bytes.

An allocation failure includes the resource identity, Vulkan operation/result,
requested bytes, current allocation count, and accounted renderer bytes.

## Validation

Build and staging use the single `heavy_ops` lane through `tools/run-heavy`,
with at most two compiler jobs.

The canonical runtime command launches `AnomalyR5.exe` as an independent
systemd user unit, omits `-noprefetch`, enables
`-skip_load_screen_confirmation`, and directly loads
`player/quicksave_4`.

Acceptance requires two fresh-process runs:

1. The loading confirmation is reached and automatically dismissed.
2. No texture is rejected by an artificial residency limit.
3. Every successfully decoded requested texture has a canonical cached sampled
   image.
4. The process reaches gameplay without fatal dialog, allocation failure, or
   OOM.
5. A gameplay screenshot is captured two seconds after auto-dismiss.
6. The process remains alive for 60 seconds after the screenshot.
7. Process peak memory, GPU memory samples, renderer allocation totals, logs,
   and screenshots are retained.

The stop condition is resource-lifetime acceptance, not complete visual parity.
Any newly visible shader, lighting, vegetation, HUD, or material defect becomes
a later parity task.
