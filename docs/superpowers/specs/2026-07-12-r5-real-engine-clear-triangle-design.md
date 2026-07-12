# R5 Real-Engine Clear/Triangle Vertical Slice

Status: approved for implementation

Date: 2026-07-12

Linear issue: XRA-79

## Scope Contract

This is an explicitly mandated production feature with one objective: prove the
first Vulkan R5 frame through the existing real game executable and its
`Device.Run` lifecycle. The final artifact is a selectable
`renderer_r5` backend in `xrRenderPC_R5`, built as the `r5-vulkan` variant,
which first clears and presents and then draws one triangle. Its output identity
is `AnomalyR5`, with only the existing platform suffix added where required.

This design deliberately replaces the broader early-tracer constraint in the
program design for XRA-79 only. It is integration evidence, not R4 parity. The
existing MinGW/Wine executable is the first lane. Native Linux validation follows
on the same backend only after its minimum platform/build seam exists; creating
that seam is separate work and is not absorbed into XRA-79. This does not make
XRA-70 a global prerequisite for the MinGW/Wine slice.

The canonical identities are fixed:

- runtime selector: `renderer_r5`;
- renderer module/source boundary: `xrRenderPC_R5`;
- capability label: `XRAY_R5_V1`;
- CMake build variant: `r5-vulkan`.
- output identity: `AnomalyR5` plus a platform suffix only.

R4-Vulkan names are prohibited. R4 remains the DX11 reference renderer.

## Minimum Engine Integration

The `r5-vulkan` build defines `STATIC_RENDERER_R5` and contains R5 rather than
statically initializing R4. The existing renderer list and console selection
recognize `renderer_r5`. A compile-time `CRenderDevice` branch directly
constructs and owns the R5 `IRenderDeviceRender`; it does not use or generalize
`dxRenderFactory`. The executable still creates the engine `CRenderDevice`,
enters `Device.Run`, pumps the existing SDL platform events, calls the R5 frame
lifecycle, and exits through normal engine shutdown. A standalone SDL or Vulkan
program is out of scope.

For these two tracer layers only, `STATIC_RENDERER_R5` locally bypasses ordinary
renderer-client initialization and callbacks that would immediately require the
unimplemented ImGui, resource, shader, UI, menu, or level renderer. Implementation
must enumerate the exact current call sites from source evidence and keep every
bypass explicitly R5-conditional. It must not generalize `dxRenderFactory`, add
a broad abstraction, or create a subsystem of no-op R4 interfaces.

If legacy R4 objects must remain linked temporarily to satisfy unused symbols,
that is a link-only tracer constraint: they are never initialized or called and
provide no R5 behavior. Removing that constraint belongs to a separately scoped
renderer-interface seam, not this slice.

Only the engine seams required by that path may change:

- renderer build/selection, the R5 device-render implementation, and its direct
  compile-time bootstrap;
- `CRenderDevice` bootstrap where its current unconditional R4 `HWND` request
  prevents R5 initialization;
- `WindowCreateDesc`, which declares the requested graphics capability before
  `create_main_window` is called;
- the existing SDL `PlatformRuntime` adapter, extended with a narrow R5 Vulkan
  extension-query and surface create/destroy service.

An R5 `WindowCreateDesc` requests Vulkan capability, causing the SDL adapter to
add `SDL_WINDOW_VULKAN` during `SDL_CreateWindow`; non-R5 windows do not receive
that flag. The surface service exposes the instance extensions required by SDL
and performs SDL's create/destroy operations for a `VkSurfaceKHR` on that
already-owned main window. R5 owns the resulting surface lifetime and orders
those operations.
Ordinary engine-facing platform APIs remain free of `SDL_Window*` and Vulkan
handles.
SDL retains window ownership. R5 owns the Vulkan instance, selected physical
device, logical device, queues, surface after creation, swapchain, image views,
synchronization, command objects, render pass, and pipeline.

Initialization is all-or-nothing. A Vulkan or `XRAY_R5_V1` requirement failure
logs the failing operation and terminates R5 initialization; it never silently
loads R4 or reports a successful `renderer_r5` selection. Partial objects unwind
in reverse ownership order. Shutdown waits for in-flight R5 work before
destroying swapchain-dependent objects, then the device, surface, and instance.
The R5 surface is always destroyed before `PlatformRuntime` destroys its SDL
window.

## Progressive Fidelity

Both layers stay within XRA-79 and are recorded as issue comments, not new
tasks, subtasks, milestones, or infrastructure.

### Sketch: real-engine clear and present

R5 creates a Vulkan instance, asks the current `PlatformRuntime` to create the
SDL Vulkan surface, and enforces the frozen `XRAY_R5_V1` bootstrap contract:

- Vulkan 1.1 or newer;
- `VK_KHR_swapchain`;
- one queue family, or a graphics/present pair, supporting both roles;
- at least one usable SDL-surface format and present mode.

There is no optional feature shopping in this slice. R5 creates a swapchain from
the observed pixel size. The normal engine frame calls acquire, records a color
clear, submits, and presents.

When `VK_LAYER_KHRONOS_validation` and `VK_EXT_debug_utils` are available, the
smoke lane enables them and treats their errors as failures. Their absence is
logged explicitly; that run may prove rendering but must not be described as
validation-clean.

Resize, minimize, restore, and out-of-date/suboptimal results are handled only
as far as this visible path needs: zero-size/minimized windows pause presentation;
a restored non-zero pixel size recreates swapchain-dependent objects without
recreating the SDL window or Vulkan device. Quit follows normal engine event and
shutdown handling.

Reviewable evidence is:

- a MinGW `r5-vulkan` build configured with
  `-DCMAKE_EXPORT_COMPILE_COMMANDS=1`;
- a Wine/winevulkan launch of `AnomalyR5` explicitly selecting `renderer_r5`;
- a visible stable cleared window through `Device.Run`;
- successful resize/minimize/restore and clean exit;
- renderer/GPU/driver/capability logging and, when the validation facilities are
  present, no Vulkan validation errors.

The Sketch stop condition is met when that evidence passes through MinGW/Wine
on the local RTX 3050M. Do not add triangle, resources, or generalized renderer
facilities before it passes.

### Block-in: generated-position triangle

After the Sketch passes, the same R5 frame records one graphics draw between the
clear and present operations. Vertex positions are generated in the vertex
shader, so there are no vertex/index buffers. The backend embeds reviewed,
known-good SPIR-V for one vertex and one fragment shader and builds one fixed
pipeline for the swapchain format. There are no descriptors, textures, runtime
shader compiler, shader loader, cache, or general resource API.

Reviewable evidence is the Sketch evidence plus a visible triangle, repeated
frames without validation errors when validation is available,
resize/minimize/restore with the triangle returning, and clean shutdown.
Platform-specific behavior remains confined to SDL/Vulkan loader and surface
boundaries.

The Block-in stop condition is met when the real executable shows the triangle
and completes the lifecycle smoke through MinGW/Wine. When the separately owned
minimum native Linux platform/build seam becomes available, the same R5 backend
must pass the equivalent native Linux smoke before being described as validated
on Linux; that later lane does not expand XRA-79's implementation scope.
External AMD evidence is not a gate for this slice.

## Explicit Deferrals

XRA-79 does not introduce or redesign the resource system, overlay VFS, shader
corpus or compiler, shader permutations, reflection, descriptors, allocation
frameworks, semantic render packets, UI/menu/level rendering, captures, caches,
device-loss recovery, broad renderer abstractions, performance work, or R4
parity. A failure may justify the smallest local correction needed for this
slice; it does not promote a deferred area into the objective without explicit
re-scoping approval.
