# Vulkan-Headers provenance

- Upstream: https://github.com/KhronosGroup/Vulkan-Headers
- Tag: `vulkan-sdk-1.4.370.0`
- Commit: `ca4ece43971296ea761ab4d80425b2bdc142db71`
- Vendored paths: `include/`, `LICENSES/`
- Vulkan header version: `370`

The snapshot contains only the generated public headers and their upstream
license texts. Upstream registry inputs, generators, tests, CI configuration,
and Git metadata are intentionally excluded.

Key file checksums:

```text
d9eb3e9ff2ade0ec5f63fe870781c89e7e4102982dbac59f05e5b71a010c8c2c  include/vulkan/vulkan_core.h
ace769f4cd4c69a846c1778be95bfcd326038c8adc7630584ba33bcadd2f70a5  include/vulkan/vulkan.h
```

To update, fetch a reviewed Vulkan-Headers SDK tag, replace the two vendored
paths from that exact commit, update this provenance record, and validate the
matching Volk snapshot before changing either dependency.
