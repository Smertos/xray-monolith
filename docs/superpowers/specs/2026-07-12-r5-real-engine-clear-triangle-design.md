# R5 Real-Engine Clear/Triangle Vertical Slice

Status: approved for implementation

Date: 2026-07-12

Linear issue: XRA-79

## Scope Contract

This is an explicitly mandated production feature with one objective: prove the
first Vulkan R5 frame through the real `xray_monolith` executable and its
existing `Device.Run` lifecycle. The final artifact is a selectable
`renderer_r5` backend in `xrRenderPC_R5`, built as the `r5-vulkan` variant,
which first clears and presents and then draws one triangle.

This design deliberately replaces the broader early-tracer constraint in the
program design for XRA-79 only. It is integration evidence, not R4 parity.
XRA-70 and XRA-74 are not prerequisites unless implementation evidence proves
that a missing seam owned by one of them prevents this slice.

The canonical identities are fixed:

- runtime selector: `renderer_r5`;
- renderer module/source boundary: `xrRenderPC_R5`;
- capability label: `XRAY_R5_V1`;
- CMake build variant: `r5-vulkan`.

R4-Vulkan names are prohibited. R4 remains the DX11 reference renderer.

## Minimum Engine Integration

The `r5-vulkan` build contains R5 rather than statically initializing R4. The
existing renderer list and console selection recognize `renderer_r5`, and the
chosen backend is installed through the engine's existing renderer creation
seam. The executable still creates the engine `CRenderDevice`, enters
`Device.Run`, pumps the existing SDL platform events, calls the renderer's frame
lifecycle, and exits through normal engine shutdown. A standalone SDL or Vulkan
program is out of scope.

Only the engine seams required by that path may change:

- renderer build/selection and the R5 factory/device-render implementation;
- `CRenderDevice` bootstrap where its current unconditional R4 `HWND` request
  prevents R5 initialization;
- the existing SDL `PlatformRuntime` adapter, extended with a narrow R5 Vulkan
  surface service.

The surface service exposes the instance extensions required by SDL and performs
SDL's create/destroy operations for a `VkSurfaceKHR` on the already-owned main
window. R5 owns the resulting surface lifetime and orders those operations.
Ordinary engine-facing platform APIs remain free of `SDL_Window*` and Vulkan
handles.
SDL retains window ownership. R5 owns the Vulkan instance, selected physical
device, logical device, queues, surface after creation, swapchain, image views,
synchronization, command objects, render pass, and pipeline.

Initialization is all-or-nothing. A Vulkan or `XRAY_R5_V1` requirement failure
logs the failing operation and terminates R5 initialization; it never silently
loads R4 or reports a successful `renderer_r5` selection. Partial objects unwind
in reverse ownership order. Shutdown waits for in-flight R5 work before
destroying swapchain-dependent objects, then the device, surface, instance, and
finally the SDL-owned window through `PlatformRuntime`.

## Progressive Fidelity

Both layers stay within XRA-79 and are recorded as issue comments, not new
tasks, subtasks, milestones, or infrastructure.

### Sketch: real-engine clear and present

R5 creates a Vulkan instance with validation enabled when available, asks the
current `PlatformRuntime` to create the SDL Vulkan surface, selects one graphics
and presentation-capable device/queue configuration satisfying the minimal
`XRAY_R5_V1` bootstrap requirements, and creates a swapchain from the observed
pixel size. The normal engine frame calls acquire, records a color clear,
submits, and presents.

Resize, minimize, restore, and out-of-date/suboptimal results are handled only
as far as this visible path needs: zero-size/minimized windows pause presentation;
a restored non-zero pixel size recreates swapchain-dependent objects without
recreating the SDL window or Vulkan device. Quit follows normal engine event and
shutdown handling.

Reviewable evidence is:

- a native Linux `r5-vulkan` build configured with
  `-DCMAKE_EXPORT_COMPILE_COMMANDS=1`;
- a launch of the real executable explicitly selecting `renderer_r5`;
- a visible stable cleared window through `Device.Run`;
- successful resize/minimize/restore and clean exit;
- renderer/GPU/driver/capability logging and no Vulkan validation errors.

The Sketch stop condition is met when that evidence passes on the local Linux
RTX 3050M path. Do not add triangle, resources, or generalized renderer
facilities before it passes.

### Block-in: generated-position triangle

After the Sketch passes, the same R5 frame records one graphics draw between the
clear and present operations. Vertex positions are generated in the vertex
shader, so there are no vertex/index buffers. The backend embeds reviewed,
known-good SPIR-V for one vertex and one fragment shader and builds one fixed
pipeline for the swapchain format. There are no descriptors, textures, runtime
shader compiler, shader loader, cache, or general resource API.

Reviewable evidence is the Sketch evidence plus a visible triangle, validation-
clean repeated frames, resize/minimize/restore with the triangle returning, and
clean shutdown. Once native Linux passes, the same source and renderer lifecycle
are built as the MinGW `r5-vulkan` executable and smoke-tested through
Wine/winevulkan; platform-specific behavior must remain confined to SDL/Vulkan
loader and surface boundaries.

The Block-in stop condition is met when the real executable shows the triangle
and completes the lifecycle smoke on native Linux, then the same path is shown
to build and run through MinGW/Wine. External AMD evidence is not a gate for
this slice.

## Explicit Deferrals

XRA-79 does not introduce or redesign the resource system, overlay VFS, shader
corpus or compiler, shader permutations, reflection, descriptors, allocation
frameworks, semantic render packets, UI/menu/level rendering, captures, caches,
device-loss recovery, broad renderer abstractions, performance work, or R4
parity. A failure may justify the smallest local correction needed for this
slice; it does not promote a deferred area into the objective without explicit
re-scoping approval.
