# Volk provenance

- Upstream: https://github.com/zeux/volk
- Tag: `vulkan-sdk-1.4.350.0`
- Commit: `3ca312a4f38baa63d8006b6905abbeeb89c8087d`
- Vendored paths: `volk.c`, `volk.h`, `LICENSE.md`
- Generated Vulkan header version: `350`

This snapshot is paired with the vendored Vulkan-Headers version. Upstream
tests, build files, generator, CI configuration, and Git metadata are
intentionally excluded because R5 supplies the small local CMake target.

Key file checksums:

```text
698571dde0c43bc296ab5997ffebf5d8176a9d9e586894590069dbae5ace3c68  volk.c
479bab725a424d54715fe9e54b1a69b344a9c36fb617c9aa2cc4289814d8acdf  volk.h
```

To update, fetch a reviewed Volk SDK tag whose generated
`VOLK_HEADER_VERSION` matches the vendored Vulkan-Headers
`VK_HEADER_VERSION`, replace the three vendored upstream files, update this
provenance record, and run the native Linux and MinGW R5 validation lanes.
