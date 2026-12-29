# Tracy provenance

- Upstream: https://github.com/wolfpld/tracy
- Tag: `v0.15.1`
- Commit: `460c346d4ffae20469ce628e102ba13aace947e7`
- Archive: `https://github.com/wolfpld/tracy/archive/refs/tags/v0.15.1.tar.gz`,
  SHA-256 `a76f40ad734dcbf1f0fcb9b010b20be7aa61799ccd1f0cfd9204d741055625a4`
- Vendored paths, without changes: `LICENSE` and, from `public/`, `TracyClient.cpp`,
  `client/`, `common/`, `tracy/Tracy.hpp` and `tracy/TracyC.h`

Only the client is here, which the game contains. Not included are the parts for
macOS and ROCm, the bindings for graphics APIs, libbacktrace, the server and the
programs. `src/xrProfiler` builds the client and is the only code that uses it.

`tools/ci/build-tracy-tools` builds `tracy-capture` and `tracy-csvexport` from the
archive above. The client and the programs must have the same version, so change
the version and the checksum there too.
