# R5 Main-Menu Render-Graph Input Design

## Objective

Show the existing R5 main menu through the active JSON render graph instead of
letting the bootstrap graph replace it with a diagnostic color.

## Design

The legacy R5 forward-overlay subpass remains the producer for this slice. It
stores the completed world and UI image in `R5FrameResource::SceneColor` with a
shader-read final layout. The renderer registers that image contract as the
engine builtin `builtin.frame.scene_color` with type
`image2d<scene_color>`.

Render-graph resource lowering treats image-valued builtins as external input
images. They are not allocated or destroyed by the graph, but they do receive
node-local descriptors and synchronization plans. At frame execution, the
backend resolves named external images against the acquired swapchain image,
updates only the descriptor set for the completed frame-in-flight slot, and
records the planned barrier from the external producer to shader sampling.

The production bootstrap graph contains one fullscreen graphics node. Its
`scene` input reads `builtin.frame.scene_color`; its external `frame` output is
the swapchain image. The fullscreen shader copies the scene input to the
present output. The obsolete constant-color scene node is no longer live.

## Safety and Lifetime

R5 keeps two frames in flight. A node-local external descriptor is updated only
after the fence for that frame slot has completed. Swapchain images and the
legacy scene-color images are resolved by the current acquired image index,
not by the frame-in-flight index.

The graph owns neither external image. Swapchain recreation restages graph
layouts and descriptors against the replacement extent resources.

## Validation

Contract tests cover builtin image lowering, external image resolution,
synchronization, descriptor update safety, and production graph compilation.
The slice is complete when native tests and builds pass and a disposable
Anomaly menu launch shows the real menu with the graph execution marker and no
Vulkan validation errors.
