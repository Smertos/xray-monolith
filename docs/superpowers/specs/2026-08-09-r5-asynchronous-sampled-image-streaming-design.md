# R5 Asynchronous Sampled-Image Streaming Design

Date: 2026-08-09
Status: Approved for implementation

## Objective

Remove sampled-image creation and destruction stalls from R5. Loading a DDS
must not drain the Vulkan device, allocate and destroy a fence for one image,
or block the caller until one graphics-queue copy completes.

The completed feature keeps the existing `TextureHandle` contract, batches
uploads through persistent staging memory, prepares DDS data on workers,
publishes completed images on the render thread, and retires images after GPU
use without `vkDeviceWaitIdle`.

## Existing problem

`VulkanCore::create_sampled_image` currently performs this sequence for every
new texture:

1. Drain the device with `vkDeviceWaitIdle`.
2. Allocate and fill a one-use staging buffer.
3. Allocate an image.
4. Allocate and record a one-use command buffer.
5. Submit it on the graphics queue with a new fence.
6. Wait indefinitely for that fence.
7. Destroy the staging resources and fence.
8. Publish the texture.

The last validated level load admitted at least 320 world textures and copied
641 MiB of DDS payload. Caches avoid duplicate admissions, but each first
admission is serialized. Sampled-image destruction also drains the device.

VMA now owns the allocations, but it does not schedule uploads or retirement.

## Considered approaches

### Keep the synchronous API and only remove `vkDeviceWaitIdle`

This is the smallest change. It avoids the global drain, but the caller still
waits on one fence per image. It does not batch work, move preparation off the
caller, or fix destruction.

### Batch only during level loading

This removes hundreds of submissions during initial loading. It does not cover
weather, UI, scripted material changes, or other textures first encountered
during gameplay. It also requires a special loading-only API.

### Persistent asynchronous residency pipeline

This is the selected approach. One resource state model covers loading and
gameplay. Existing consumers keep stable handles and see a fallback image until
the requested image becomes resident. Loading can explicitly flush the same
pipeline when it requires all requested assets before the first frame.

## Public contract

`TextureHandle` remains the only texture identity exposed above the R5 device
layer. A live texture resource has one of these states:

- `Preparing`: a worker is reading and validating DDS data.
- `Uploading`: the image and its staging copy belong to a submitted batch.
- `Resident`: descriptors refer to the requested image.
- `Failed`: descriptors continue to refer to the fallback image.
- `Retiring`: the handle is no longer consumable; owned Vulkan resources wait
  for their last submission value before destruction.

Reserving a texture returns a handle immediately. Its descriptors initially
refer to a permanent one-pixel fallback. Residency replaces those descriptor
contents without changing the handle or material.

The old prepared-memory entry point remains available for bootstrap and tests,
but it enqueues work instead of waiting for it.

## Components

### CPU preparation queue

Two owned worker threads process bounded requests. A request contains a
canonical resolved path, color-space intent, expected dimensionality, and the
reserved handle generation. Workers read through the existing VFS, copy the DDS
payload into owned storage, and run `parse_dds`.

Completed packages contain owned bytes, owned subresource descriptions, parsed
metadata, and the original handle generation. The render thread rejects stale
or cancelled generations before handing a package to Vulkan upload.

The queue is bounded by bytes as well as request count. Producers retain the
fallback texture when the limit is reached rather than allowing unbounded RAM
growth.

### Sampled-image upload queue

The Vulkan side owns:

- A persistent mapped VMA staging ring split into reusable chunks.
- A transfer command pool and reusable command buffers.
- One timeline semaphore and monotonically increasing submission values.
- Pending batches, in-flight staging ranges, and completion records.

The upload worker copies prepared bytes into mapped staging ranges, creates the
destination image, records `vkCmdCopyBufferToImage2`, and submits a batch. It
does not allocate a fence per image and does not wait for completion.

A transfer-only queue is used when the device exposes one. Otherwise the
graphics queue is used behind the renderer's queue-submit mutex. Sampled images
use concurrent queue-family sharing when transfer and graphics families differ,
avoiding ownership-transfer command buffers.

### Render-thread publication

At frame begin, the render thread queries the upload timeline and drains
completed records. For each still-live handle it creates or adopts the final
view, changes descriptor contents from fallback to resident, updates cached
metadata, and marks the resource resident.

Failed or stale records are destroyed without publication. Material, UI, and
bindless descriptor users retain their existing handle and therefore require no
object replacement.

### Retirement

Every submitted frame has a serial. A texture release records the greatest
serial that may reference its descriptors or image. Descriptor slots and image
resources enter retirement lists. Frame-fence or upload-timeline progress drains
those lists. Normal release never calls `vkDeviceWaitIdle`.

Shutdown remains allowed to perform one final device wait after workers stop and
queues are joined.

## Synchronization and layouts

Upload batches use synchronization2 commands. Each destination image is
initialized from `UNDEFINED`, copied as `TRANSFER_DST_OPTIMAL`, and made readable
before publication. The render thread publishes only completed upload values,
so ordinary graphics submissions do not need an upload wait and the CPU never
waits during gameplay.

`VK_KHR_unified_image_layouts` is a compatible follow-up but is not required by
this feature. The upload pipeline retains explicit layouts on unsupported
devices.

## Loading and gameplay behavior

Level loading may request a flush point. A flush submits all prepared packages
as one or a few batches and waits once for the highest required timeline value.
This preserves the requirement that the first gameplay frame can have complete
assets without restoring per-texture waits.

Requests made during gameplay remain asynchronous. Until residency, draws use
the fallback texture. Environment and UI caches refresh dimensions and metadata
after residency without changing the handle.

## Error handling

- Missing or invalid DDS data transitions the handle to `Failed` and retains
  fallback descriptors.
- Allocation or submission failure reports one diagnostic for the batch and
  fails its handles without leaking staging or image resources.
- Device loss stops new work, joins workers, and leaves final cleanup to the
  existing fatal/shutdown path.
- Queue shutdown cancels unstarted requests and drains or destroys completed
  packages before VMA shutdown.

## Observability

R5 reports bounded counters rather than one line per texture:

- preparation queued/ready/failed bytes;
- upload pending/in-flight/completed bytes;
- staging allocated/used bytes and chunk count;
- batch count and average images per batch;
- resident/pending/retired texture counts;
- explicit loading flush count and duration.

## Test seams

The public scheduler seam is tested without a GPU:

- state transitions preserve handle generation;
- completed stale work is rejected;
- batch limits group several images into one submission;
- staging ranges are not reused before their timeline value;
- failed preparation retains fallback state;
- release moves resources to retirement and completion frees them once;
- shutdown cancels and joins queued work.

Existing Vulkan-core tests cover handle ownership, descriptor publication, and
capability negotiation. Native GPU-assisted and synchronization-validation
gameplay runs cover the integrated Vulkan path.

## Acceptance criteria

- No sampled-image creation or ordinary destruction path calls
  `vkDeviceWaitIdle`.
- No sampled-image upload creates or waits for a per-image fence.
- Multiple requested images are observable in one upload batch.
- DDS preparation and staging copies execute outside the caller thread.
- Pending handles safely render with fallback data.
- Resident publication and destruction are timeline/frame-retired.
- Native build and all registered tests pass.
- GPU-assisted and synchronization validation reach gameplay without new
  errors, and every test game is stopped afterward.
