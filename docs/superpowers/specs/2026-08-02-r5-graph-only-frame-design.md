# R5 Graph-Only Frame Design

## Objective

Make the active R5 render graph the only code allowed to record rendering
commands for a frame. Preserve the complete interactive main menu while
accepting that gameplay world rendering can remain blank until later graph
nodes replace the disconnected legacy passes.

The observable proof is a main-menu frame produced by graph nodes without a
`vkCmdBeginRenderPass`, legacy subpass, lighting, combine, luminance, or legacy
post-combine command in the submitted command buffer.

## Scope

This slice hard-disables legacy command execution. It does not simultaneously
delete every legacy render-pass, framebuffer, pipeline, descriptor, or shader
construction path. Those objects can remain dormant until later bounded
deletion slices establish which initialization dependencies are still useful.

The slice includes:

- a graph-native UI draw stream;
- a work-driven UI graph node;
- dynamic-rendering-compatible UI pipelines;
- a graph-only begin/end-frame path;
- explicit rejection of legacy world and lighting recording;
- graph-only diagnostics and contract tests;
- a real Anomaly main-menu smoke test.

It excludes world, HUD-world, lighting, shadow, particle, post-processing, and
gameplay parity migrations. Engine UI and fonts are included because the main
menu depends on them.

## Frame Ownership

When an R5 graph generation is active, `VulkanCore::begin_frame_impl` acquires
the swapchain image, resets and begins the command buffer, publishes viewport
state, and opens no rendering scope. In particular, it does not call
`vkCmdBeginRenderPass`.

All legacy world, G-buffer, light, emissive, combine, luminance, and immediate
UI recording entry points must issue no Vulkan draw or render-pass commands in
graph-only mode. World-facing entry points return a nonfatal ignored result so
the engine can reach the menu and gameplay UI. A bounded diagnostic reports
the ignored packet counts without logging every rejected draw.

`VulkanCore::end_frame_impl` executes the active graph, records screenshot
readback when requested, closes the command buffer, submits it, and presents.
It does not end a legacy render pass and has no legacy fallback. A missing or
unexecutable graph fails the frame explicitly.

Failed graph hot reloads continue to retain the last valid active generation.
They never reactivate the legacy frame path.

## UI Draw Stream

The engine registers this builtin:

```text
builtin.draw_stream.ui : draw_stream<ui>
```

`R5UIRender::FlushPrimitive` continues to build the engine-facing `UiDraw`.
`VulkanCore::record_ui_draw` changes from immediate recording to packet
submission:

1. Validate the texture, topology, scissor, and frame state.
2. Allocate vertex and index bytes from the current frame-in-flight upload
   arena.
3. Copy and flush the geometry immediately while the caller's CPU arrays are
   valid.
4. Append an `R5UiDrawPacket` containing buffer identity and offsets, counts,
   texture identity, topology class, scissor, and required blend state.

The packet vector belongs to one frame-in-flight slot. It is reset only after
that slot's fence completes. A packet cannot reference caller memory and cannot
survive into another frame slot.

Submission order is draw order. The graph executor does not sort, merge, or
reorder UI packets in this slice.

## JSON Graph Contract

The main UI node declares its execution dependency through the existing
`work` object:

```json
{
  "id": "main_ui",
  "kind": "graphics",
  "work": {
    "source": "builtin.draw_stream.ui",
    "type": "draw_stream<ui>",
    "operation": "draw_ui"
  },
  "outputs": {
    "color": {
      "type": "image2d<scene_color>",
      "extent": "frame",
      "lifetime": "transient",
      "binding": {
        "class": "color_attachment",
        "visibility": ["fragment"],
        "location": 0,
        "load": "discard",
        "store": "store"
      }
    }
  }
}
```

`work` is an execution dependency, not a shader descriptor. Compilation
validates that its source and type match a registered builtin and that
`draw_ui` is a supported operation for a graphics node.

`main_ui` intentionally has no generic fullscreen `program`. A known
work-driven operation supplies its specialized pipeline family through the
backend executor. The compiler accepts a program-less graphics node only for a
recognized work operation; ordinary graphics nodes still require their JSON
shader program. This prevents construction of an unused generic pipeline that
could obscure which code performs the UI draws.

The existing fullscreen present node consumes `main_ui.color` and writes the
external swapchain frame. The temporary `builtin.frame.scene_color` bridge and
its external descriptor update are removed.

## Graph UI Executor

The Vulkan rendering plan identifies `draw_ui` as a work-driven graphics
operation. At execution it:

1. Applies the synchronization plan for `main_ui.color`.
2. Begins dynamic rendering with a discarded/cleared color attachment.
3. Sets the frame viewport.
4. Iterates the current frame's UI packets in submission order.
5. Selects the graph-compatible UI pipeline for the packet topology class.
6. Binds the packet texture descriptor, upload buffer, offsets, scissor, and
   index type.
7. Issues `vkCmdDrawIndexed`.
8. Ends dynamic rendering.

The UI pipeline family retains the current R5 UI shader and texture descriptor
contract, but its pipelines use `VkPipelineRenderingCreateInfo` instead of the
legacy render pass and subpass. Only the graph UI executor can bind these
pipelines in graph-only mode.

The generic fullscreen executor remains responsible for the following present
node. This keeps the UI color intermediate consistent with the future ordering
of world, post-processing, and UI nodes.

## Error Handling and Diagnostics

- Graph loading or materialization failure prevents graph-only rendering from
  starting and reports the precise graph diagnostic.
- A per-frame graph execution failure fails that frame; it never falls back to
  a legacy pass.
- Invalid UI packets are rejected before entering the stream and retain the
  existing engine-facing diagnostic behavior.
- Upload exhaustion rejects the affected packet without recording partial
  geometry.
- A graph node with an unsupported work operation is rejected transactionally.
- The renderer emits one `XRAY_R5_GRAPH_ONLY` startup marker and one bounded
  ignored-legacy-packet summary when applicable.

## Validation

Static and unit contracts must prove:

- graph-only begin-frame records no `vkCmdBeginRenderPass`;
- graph-only end-frame records no legacy subpass, combine, luminance, or post
  pass;
- UI submission copies caller geometry and preserves packet order;
- UI packet storage is isolated by the two frame-in-flight slots;
- a pending frame fence prevents its packet arena from being reset;
- `draw_ui` accepts only `draw_stream<ui>` and graphics nodes;
- the rendering plan assigns the work-driven executor and dynamic-rendering
  attachment;
- an absent active graph cannot select a legacy fallback;
- the production graph contains `main_ui` followed by the present node.

Runtime validation uses only the disposable Anomaly smoke root. The final
MinGW executable and rebuilt repository gamedata archive must show:

- the complete interactive 1920x1080 main menu;
- `XRAY_R5_GRAPH_ONLY` and graph execution markers;
- a swapchain screenshot captured after the graph;
- no graph synchronization, descriptor, rendering-scope, or lifetime
  validation errors;
- clean shutdown;
- no legacy render-pass execution marker.

## Stop Condition

The slice is complete when the final submitted R5 menu frame is graph-only and
visually matches the currently working menu. Blank gameplay world rendering is
an accepted temporary result. Deleting dormant legacy construction and adding
world graph nodes are separate follow-up slices.
