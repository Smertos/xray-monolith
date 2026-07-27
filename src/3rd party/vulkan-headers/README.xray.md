# Vulkan-Headers provenance

- Upstream: https://github.com/KhronosGroup/Vulkan-Headers
- Tag: `vulkan-sdk-1.4.350.0`
- Commit: `8864cdc896bbc2a9b6eb36b3218fc9ef57908d77`
- Vendored paths: `include/`, `LICENSES/`
- Vulkan header version: `350`

The snapshot contains only the generated public headers and their upstream
license texts. Upstream registry inputs, generators, tests, CI configuration,
and Git metadata are intentionally excluded.

Key file checksums:

```text
6d2ba4755774b1d129da6b8e661268b494d2d609df6217c6b6485acf7666b6c2  include/vulkan/vulkan_core.h
72b952cc6de70ee12d118d3095e80346b42ff01cfc6f2bbb37ec01800eab1da6  include/vulkan/vulkan.h
```

To update, fetch a reviewed Vulkan-Headers SDK tag, replace the two vendored
paths from that exact commit, update this provenance record, and validate the
matching Volk snapshot before changing either dependency.
