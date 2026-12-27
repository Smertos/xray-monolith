# DirectX Shader Compiler

This directory contains the API headers and x86-64 runtime libraries from
Microsoft DirectX Shader Compiler release `v1.9.2602.24`.

Upstream:

- <https://github.com/microsoft/DirectXShaderCompiler>
- <https://github.com/microsoft/DirectXShaderCompiler/releases/tag/v1.9.2602.24>

Release archives:

| Platform | Asset | SHA-256 |
| --- | --- | --- |
| Windows x64 | `dxc_2026_05_27.zip` | `cf658aacf070d3045e31b8f1f8a696c2945f37c1095019481ef7c513368db3b4` |
| Linux x86-64 | `linux_dxc_2026_05_26.x86_64.tar.gz` | `928b3e9986d11dc4279050e02340950c29bcbd1e5efb9d3ded9669dade37639d` |

Vendored runtime checksums:

| File | SHA-256 |
| --- | --- |
| `bin/windows-x64/dxcompiler.dll` | `9b5e10ed756c461b4ec2c83a99f1d6ace20e97826e9c0b0e966b7b1cd6f2aec6` |
| `lib/windows-x64/dxcompiler.lib` | `dd837c4f45a401652e66df30fb944999b4e150c046ca41701e06429f7e2f7083` |
| `lib/linux-x86_64/libdxcompiler.so` | `4644fa7a85e226cd3d635d470cd1ba0f1e43509b83d17aba6a00cc2bf28828a0` |
| `include/dxc/dxcapi.h` | `1855295d3e9ed604a8f2b9dbd415a9d8f39f9e78b386f2f46fd00615da2cdfee` |

`dxcapi.h` and `WinAdapter.h` have one local change: conditions on `_WIN32` also
ask for `XRAY_PORTABLE_WINDOWS`, so that the Windows build without the Windows SDK
gets the COM declarations of `WinAdapter.h`. The checksum above is for the
original file.

The ordinary engine build links these prebuilt libraries; it does not build
DXC's LLVM/Clang sources. Update by downloading both assets, verifying their
archive checksums, replacing the matching extracted files and licenses, then
running the native and Windows shader-compiler tests.
