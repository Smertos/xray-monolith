# R5 Vulkan Memory Allocator Adoption Design

## Objective

Adopt Vulkan Memory Allocator (VMA) as the sole owner of ordinary Vulkan
device-memory allocations in the R5 renderer. Reduce driver allocation count,
centralize memory-type selection and mapped-memory handling, and add a stable
renderer-owned seam for future memory budgets and render-graph aliasing.

VMA manages Vulkan device memory only. It does not replace `xrMemory` or change
CPU heap ownership elsewhere in the engine.

## Selected Design

Vendor the upstream MIT-licensed VMA 3.4.0 single header beside the existing
vendored Vulkan headers and Volk. Compile its implementation once in
`xrRenderPC_R5Core`. Configure it for `VK_NO_PROTOTYPES` and import Vulkan
functions from Volk after `volkLoadDevice`.

Add one renderer-owned `R5VulkanMemoryAllocator` module. It owns the
`VmaAllocator` and exposes typed operations for:

- device-local buffers and images;
- persistently mapped sequential-write upload and uniform buffers;
- host-cached readback buffers;
- allocation mapping, flushing, invalidation, naming, and destruction; and
- optional heap-budget and statistics queries.

Renderer resource records store `VmaAllocation` beside their `VkBuffer` or
`VkImage`. They no longer store or free `VkDeviceMemory` directly. Image views,
descriptors, command recording, synchronization, and graph lifetime decisions
remain outside the allocator.

The allocator is created after the logical device and Volk device table are
ready. It is destroyed after all R5 resources and retired render-graph
generations, and before `vkDestroyDevice`.

## Resource Policies

Device-only render targets, textures, mesh buffers, indirect buffers, and
storage buffers use `VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE`.

CPU-written buffers use `VMA_MEMORY_USAGE_AUTO` with
`VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT` and persistent
mapping. CPU-read screenshot buffers use
`VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT` and prefer host-cached memory.

Mapped resources use VMA mapping and `vmaFlushAllocation` or
`vmaInvalidateAllocation`. Code must not construct raw mapped ranges from a
VMA-owned `VkDeviceMemory`, because a VMA allocation may begin at a nonzero
block offset.

Default VMA pools and allocation heuristics are used initially. No custom
pools, explicit defragmentation, temporal graph aliasing, or `xrMemory` host
callbacks are part of this adoption.

## Render-Graph Boundary

Raise `R5RenderGraphVulkanLayoutApi` from raw Vulkan allocation, binding, and
freeing calls to complete buffer/image allocation and destruction operations.
This keeps the graph independently testable without exposing VMA internals to
its fake Vulkan backend.

Each graph resource keeps one allocation handle per frame in flight. Publishing,
retirement serials, and destruction ordering remain unchanged. Ordinary VMA
suballocation does not imply temporal aliasing between graph resources.

## Error Handling and Diagnostics

All VMA failures continue through R5's existing `VkResult` diagnostics. Failed
compound resource creation must leave both the Vulkan handle and allocation
handle null. Destruction accepts partially initialized resources and clears
their handles.

Set allocation names from existing R5 diagnostic labels where practical.
Support `VK_EXT_memory_budget` only when the selected physical device exposes
it; allocator creation and rendering must continue without the extension.
Budget statistics distinguish VMA allocation bytes from total driver-reported
heap usage while any explicitly exempt external allocations exist.

## Alternatives Rejected

- Calling VMA directly throughout `VulkanCore` would reduce boilerplate but
  expose third-party policy and lifetime details across the renderer.
- Keeping raw allocation for fixed resources while using VMA only for dynamic
  assets would leave two ownership models and incomplete allocator statistics.
- Building a custom Vulkan suballocator would duplicate mature handling for
  memory types, granularity, dedicated allocations, mapping, and budgets.

## Compatibility and Ownership

The implementation supports native Linux and MinGW R5 builds with the vendored
Vulkan headers and Volk. VMA is private to `xrRenderPC_R5Core`; it does not
change public engine interfaces or other renderer backends.

Swapchain images and other externally owned Vulkan objects are not placed under
VMA ownership. Every migrated resource family switches creation, mapping,
flushing, and destruction together. Raw and VMA destruction calls must never be
mixed for one resource.

## Validation and Stop Condition

Focused allocator tests must cover resource creation failure, mapped allocation
flush/invalidate behavior, partial cleanup, and destruction. Render-graph tests
must continue to prove per-frame creation and retirement without depending on a
real Vulkan device.

Source-contract checks must show no ordinary `vkAllocateMemory`,
`vkFreeMemory`, `vkBindBufferMemory`, or `vkBindImageMemory` ownership paths
remain in R5 outside the VMA implementation and test fakes. Native and MinGW R5
builds must pass through the serialized heavy-operation runner with no more than
four compiler jobs. The work stops after these checks and a focused
implementation commit; runtime performance claims require a separate measured
smoke or benchmark.
