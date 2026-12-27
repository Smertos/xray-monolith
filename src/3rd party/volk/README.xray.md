# Volk provenance

- Upstream: https://github.com/zeux/volk
- Tag: `vulkan-sdk-1.4.370.0`
- Commit: `14a0f437cd0991f7615044b0664d2fc297e95363`
- Vendored paths: `volk.c`, `volk.h`, `LICENSE.md`
- Generated Vulkan header version: `370`

This snapshot is paired with the vendored Vulkan-Headers version. Upstream
tests, build files, generator, CI configuration, and Git metadata are
intentionally excluded because R5 supplies the small local CMake target.

Key file checksums:

```text
585cd5c2805752c80a065d85ebc1f0d9e28317aed064a7db4e5438ce242536e4  volk.c
be34930b2ba3ab4476285be2dedfa85cdda57dee200f6f89ea2cd8443914d5b7  volk.h
```

To update, fetch a reviewed Volk SDK tag whose generated
`VOLK_HEADER_VERSION` matches the vendored Vulkan-Headers
`VK_HEADER_VERSION`, replace the three vendored upstream files, update this
provenance record, and run the native Linux and Windows R5 builds and tests.
