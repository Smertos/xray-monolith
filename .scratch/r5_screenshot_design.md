# R5 F10 Screenshot Design

## Objective

Make the existing `kSCREENSHOT`/F10 input path produce an authoritative,
full-resolution PNG of the completed R5 Vulkan frame, including HUD and UI.

## Scope

- Support only `IRender_interface::SM_NORMAL` through
  `R5RenderInterface::Screenshot`.
- Save to the existing `$screenshots$` alias using the R4-compatible naming
  shape `ss_<user>_<timestamp>_(<level>).png`. The alias resolves through the
  normal `fsgame.ltx` configuration to the app-data screenshots directory;
  R5 will not invent a renderer-specific output path.
- Capture the current swapchain extent and preserve the displayed orientation
  and BGRA/RGBA channel order.
- Keep `TakeScreenshot`, savegame, cubemap, level-map, multiplayer-memory, and
  asynchronous screenshot modes outside this change.

## Data Flow

1. F10 reaches the existing `kSCREENSHOT` handler, which calls
   `Render->Screenshot(SM_NORMAL)`.
2. `R5RenderInterface` uses the same timestamp, user, level-name, and
   `$screenshots$` conventions as R4, then submits one pending request to
   `R5RenderDeviceRender`/`VulkanCore`.
3. At the end of the next fully rendered frame, after the render pass and
   before presentation, `VulkanCore` transitions the acquired swapchain image
   from present layout to transfer-source layout, copies it into a tightly
   packed host-visible staging buffer, and transitions it back.
4. The graphics submission completes and the CPU waits for its fence. The game
   may remain frozen until readback, PNG encoding, and file writing all finish;
   screenshot latency is not an acceptance constraint.
5. The mapped BGRA/RGBA bytes are encoded as PNG through the same shared
   `xrImageCodec` library used by R4 and written through
   `FS.w_open("$screenshots$", filename)`.
6. The frame is presented normally and the request is cleared.

## Vulkan Resource Rules

- Request `VK_IMAGE_USAGE_TRANSFER_SRC_BIT` when creating the swapchain, but
  only if the surface reports that usage as supported. If unsupported, reject
  screenshot requests non-fatally with a clear log message.
- Use a host-visible staging buffer sized with overflow-checked
  `width * height * 4` arithmetic.
- Prefer coherent memory. If the selected memory is non-coherent, invalidate
  the mapped range before reading it.
- Destroy or reuse the staging allocation safely during completion, swapchain
  recreation, shutdown, and failed-frame cleanup.
- A screenshot failure must not make the renderer fatal or prevent presenting
  the frame.

## Request Semantics

- Keep at most one pending request. Repeated F10 presses before completion are
  rejected with a log message; they do not allocate an unbounded queue.
- A request made outside an active frame is captured on the next complete
  frame.
- The output includes world, compose pass, forward pass, HUD, and UI because
  the copy occurs after the render pass ends.

## Error Handling

- Unsupported swapchain transfer usage, allocation failure, mapping failure,
  image-encoding failure, and file-write failure are logged and retire only the
  screenshot request.
- Swapchain recreation retires a pending request rather than capturing from a
  stale image.
- Existing unsupported screenshot modes keep their present behavior and are
  not silently treated as normal screenshots.

## Validation

1. Build and stage `AnomalyR5.exe` through the heavy-operations lane.
2. Launch the canonical `quicksave_4` direct-save smoke run.
3. Inject F10 and verify exactly one new PNG appears under the smoke root's
   `$screenshots$` location.
4. Verify the PNG decodes, is 1920x1080 for the current smoke window, contains
   HUD/UI, has correct orientation and channel order, and matches the live
   frame.
5. Trigger F10 twice rapidly and verify bounded rejection without a crash.
6. Confirm the Vulkan log contains no validation or fatal errors.

## Stop Condition

The feature is complete when F10 reliably writes one visually correct
full-resolution PNG during the canonical R5 smoke run. No other screenshot
mode is required.
