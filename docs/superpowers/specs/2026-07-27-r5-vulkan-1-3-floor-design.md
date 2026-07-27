# R5 Vulkan 1.3 Floor Design

## Objective

Make Vulkan 1.3 the hard minimum API version for R5 so later adoption of
Vulkan 1.3 facilities can be delivered as separate, focused changes.

## Scope

- Reject Vulkan loaders older than 1.3.
- Reject physical devices whose advertised API version is older than 1.3.
- Request `VK_API_VERSION_1_3` through `VkApplicationInfo`.
- Update R5 diagnostics and focused capability tests to describe the 1.3
  requirement.

## Non-goals

- Do not enable a Vulkan 1.2 or 1.3 feature chain.
- Do not adopt dynamic rendering, Synchronization 2, additional dynamic state,
  descriptor indexing, or bindless resources.
- Do not change render passes, descriptors, pipelines, synchronization, HLSL,
  SPIR-V binaries, or shader compilation.
- Do not provide a Vulkan 1.1 fallback.

Shader provenance remains at its actual Vulkan 1.1 compilation target. Those
shaders remain valid when used by a Vulkan 1.3 application.

## Validation

- Focused R5 Vulkan-core capability tests cover rejection below Vulkan 1.3 and
  acceptance at Vulkan 1.3.
- Native R5 targets build successfully.
- MinGW R5 targets build successfully.

The change is complete when the focused tests and both build lanes pass without
introducing feature or rendering-path changes.
