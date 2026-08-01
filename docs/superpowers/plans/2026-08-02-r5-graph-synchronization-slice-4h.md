# R5 graph synchronization planning slice 4h

## Objective

Lower the live graph's symbolic image uses into a deterministic Vulkan 1.3
synchronization2 plan before any command recording exists.

## Expected outcome

- Every live node has an ordered list of image barriers that execute before
  that node.
- Barrier plans retain symbolic resource names rather than `VkImage` handles;
  the future frame recorder will resolve the correct per-frame image.
- Transient images begin from `VK_IMAGE_LAYOUT_UNDEFINED`, allowing prior
  frame contents to be discarded.
- External present images discard acquired contents from
  `VK_IMAGE_LAYOUT_UNDEFINED`, become color attachments for their producer,
  and return to present layout after the graph. This also covers first use
  after swapchain recreation without runtime layout history.
- Color attachments, sampled images, and storage images lower to explicit
  synchronization2 stage masks, access masks, and layouts.
- JSON shader visibility and input access determine shader stage and access
  masks. Invalid sampled-image writes or incompatible node kinds reject the
  whole candidate.
- The immutable synchronization plan is staged and retired with the same
  graph generation as its layouts, descriptors, and images.
- Graph reload remains transactional: synchronization failure preserves the
  previous CPU and Vulkan generations.

## Final artifact

A focused synchronization-plan compiler, generation plumbing, and native
tests for initialization, producer-to-consumer hazards, external presentation,
deterministic ordering, validation failures, and transactional staging.

## Stop condition

Stop after native and MinGW builds and contracts pass. Do not resolve symbolic
resources to frame images, call `vkCmdPipelineBarrier2`, begin dynamic
rendering, bind graph pipelines, or draw/dispatch graph nodes.
