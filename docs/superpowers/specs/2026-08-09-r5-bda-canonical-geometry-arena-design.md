# R5 BDA Canonical Geometry Arena

## Objective

R5 must stop copying the complete canonical geometry corpus after each static revision.
The renderer must upload each canonical geometry range one time to device-local memory.

This slice replaces the mapped static vertex and index corpus with append-only chunks.
The graphics queue records the first implementation of the transfer path.

## Current Problem

R5 keeps canonical vertex and index data in CPU vectors.
It also uploads the original mesh data to separate device-local buffers for legacy rendering.

The gameplay graph packs the canonical copies into one mapped static buffer.
A static revision calls `vkDeviceWaitIdle` and copies the complete corpus again.

The captured corpus used approximately 346 MiB of host-visible device-local memory.
Incremental mesh publication can copy a growing corpus many times.

## Scope

This slice includes these changes:

- Add an append-only canonical geometry arena.
- Allocate 64 MiB device-local chunks with VMA.
- Give each chunk a stable Vulkan buffer device address.
- Stage each canonical geometry range one time.
- Record the pending copies on the graphics queue.
- Read static geometry through physical storage buffer addresses.
- Keep dynamic geometry on the current per-frame descriptor path.
- Remove static vertex and index data from `gameplay_static_upload_`.
- Add counters for chunks, allocated bytes, uploaded bytes, and pending bytes.

This slice does not include these changes:

- A transfer thread or a dedicated transfer queue.
- Timeline-semaphore upload completion.
- Arena compaction or hole reuse.
- Removal of the original per-mesh buffers.
- HZB occlusion.
- Render-target format changes.

## Compiler Probe

The implementation starts with a compile-only BDA shader probe.
The probe uses the bundled DXC and the Vulkan 1.3 target.

The probe must generate a physical-storage-buffer address capability.
`spirv-val --target-env vulkan1.3` must accept the result.

If the probe fails, implementation stops before the production ABI changes.
The failure report must include the DXC version and diagnostics.

## Arena Ownership

`VulkanCore` owns one canonical geometry arena.
The arena owns all device chunks and staging chunks.

Each device chunk has these properties:

- Size: 64 MiB.
- Memory: device-local.
- Usage: storage buffer, transfer destination, and shader device address.
- Address: stable until level unload or renderer shutdown.

An item that is larger than 64 MiB gets one dedicated chunk.
The dedicated chunk size is the aligned item size.

The arena does not reuse a freed range inside a live chunk.
Mesh destruction does not move live data.

The arena counts the live ranges of each chunk.
When the last mesh of a chunk is destroyed, the arena frees the chunk.
Mesh destruction waits for the device first, so no frame in flight can read the chunk.
At level unload, the arena thus returns all chunks that contain only level geometry.
A chunk that also contains a mesh that outlives the level stays allocated.

## VMA Contract

The repository already vendors VMA under `src/3rd party/vulkan-memory-allocator`.
The implementation must continue to use this vendored copy.

The VMA allocator uses `VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT`.
Addressable buffers use `VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT`.

The memory allocator returns the buffer and its VMA allocation as one owned resource.
The arena destroys these resources only after all frame work is complete.

## Staging and Publication

Mesh creation canonicalizes the source data directly into mapped staging chunks.
This work occurs across mesh creation calls and avoids one large CPU copy.

Each staged range creates a pending copy record.
The record identifies the staging range, device range, and final access requirements.

Before the gameplay cull dispatch, the frame command buffer records all pending copies.
One Sync2 barrier makes the copied ranges available to vertex shader reads.

The renderer publishes a static geometry address only after it records the corresponding copy.
The graphics queue order makes the data available before the draw reads it.

The frame fence owns staging retirement for this slice.
Timeline-based retirement replaces this rule in the next slice.

## Geometry ABI

The geometry record has explicit static and dynamic storage modes.
A flag selects the storage mode.

Static geometry stores these values:

- A 64-bit vertex address.
- A 64-bit index address.
- Vertex count.
- Index count.
- Geometry flags.

Static canonical vertices use the fixed `R5CanonicalVertex` layout.
The shader does not need per-channel offsets for this layout.

Dynamic geometry retains byte offsets into the existing per-frame descriptor buffers.
The shader uses the current descriptor loads for this storage mode.

CPU and HLSL structures must have equal size, offsets, and alignment.
Compile-time tests must cover this contract.

## Static Cache Changes

Each mesh resource stores its arena reservation and device addresses.
The static cache builds geometry records from this metadata.

The static cache does not concatenate canonical vertex or index vectors.
The renderer releases the canonical CPU payload of a mesh after safe staging retirement.

The small geometry and material tables remain frame-safe mapped buffers.
A table revision can update these tables without copying static geometry.

The existing original vertex and index buffers remain available to legacy draw paths.
Their removal is a separate migration.

## Error Handling

Arena allocation failure rejects the mesh publication.
The renderer keeps the prior valid arena state.

Staging allocation failure rejects the new mesh publication.
The renderer does not publish an address for an incomplete copy.

Address query failure is fatal for R5 initialization.
R5 already requires `bufferDeviceAddress` during device selection.

If copy preparation fails, the renderer aborts the frame before graph execution.
The diagnostic names the affected chunk and range.

## Diagnostics

R5 reports these arena values:

- Device chunk count.
- Device bytes allocated.
- Device bytes used.
- Staging bytes allocated.
- Pending copy bytes.
- Uploaded bytes.
- Oversize chunk count.

The existing frame statistics report the CPU time for copy preparation and recording.
The old full-corpus copy counter must remain zero after initial migration.

## Validation

Focused tests cover these cases:

- The BDA shader probe compiles and passes SPIR-V validation.
- A range that crosses a chunk boundary moves to a new chunk.
- An item larger than 64 MiB gets one dedicated chunk.
- Device addresses stay stable after later allocations.
- Static and dynamic geometry records select the correct shader path.
- CPU and HLSL geometry records have the same ABI.
- Static cache revisions do not create vertex or index corpus copies.
- A failed allocation does not publish partial metadata.

The native R5 target must build successfully.
A SyncVal direct-save run must reach gameplay without validation errors.

The runtime log must show device-local chunks and uploaded byte counts.
The log must not show a full static corpus copy after later static revisions.

## Stop Condition

The slice is complete when static canonical geometry uses stable BDA chunks in gameplay.
Each canonical range must transfer one time during the tested load.

The implementation must not call `vkDeviceWaitIdle` for a static gameplay revision.
The implementation must not rebuild one contiguous static vertex or index corpus.

Timeline-backed transfer work starts only after this stop condition is satisfied.
