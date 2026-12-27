# DirectX Shader Compiler

This directory contains the API headers and x86-64 runtime libraries from
Microsoft DirectX Shader Compiler release `v1.10.2611`.

Upstream:

- <https://github.com/microsoft/DirectXShaderCompiler>
- <https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.10.2611>

Release archives:

| Platform | Asset | SHA-256 |
| --- | --- | --- |
| Windows x64 | `dxc_2026_11_26.zip` | `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113` |
| Linux x86-64 | `linux_dxc_2026_11_25.x86_x64.tar.gz` | `71ee050836a94a9086dd8dfae37c7aa82e7bec55743f4601c3c38d6fb648f005` |

Vendored runtime checksums:

| File | SHA-256 |
| --- | --- |
| `bin/windows-x64/dxcompiler.dll` | `518cca724267f5d89e1ab5610b70cdcb29311ed65bb9f20ce956f451e7245238` |
| `lib/windows-x64/dxcompiler.lib` | `374da0b5ee68be31bf178b79ca954e612ecb7aa2648e3f70fd66685593410514` |
| `lib/linux-x86_64/libdxcompiler.so` | `52876ddc5f6ebbb1e7004c588c36f9751267d0833df154eefe7941576b96a637` |
| `include/dxc/dxcapi.h` | `a8d409642ded485ea4fd4c055f1199a13538f0393755c2d958ade281afed4ca0` |

The headers are those of the Linux archive, with two local changes:

- `dxcapi.h` and `WinAdapter.h`: conditions on `_WIN32` also ask for
  `XRAY_PORTABLE_WINDOWS`, so that the Windows build without the Windows SDK gets
  the COM declarations of `WinAdapter.h`.
  `DXC_CP_WIDE` keeps its condition: wide characters have 16 bits in that build too.
- `WinAdapter.h`: `noexcept` instead of `throw()`, which C++20 removed.

The checksum of `dxcapi.h` above is for the original file.

The ordinary engine build links these prebuilt libraries; it does not build
DXC's LLVM/Clang sources. Update by downloading both assets, verifying their
archive checksums, replacing the matching extracted files and licenses, making the
local changes again, and setting `XRAY_DXC_VERSION` in `cmake/XRayDxc.cmake`. That
version is part of the key of the shader cache, so old caches are not used. Then
run the native and Windows shader-compiler tests.
