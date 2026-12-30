# Windows toolchain

This folder builds `AnomalyR5.exe` for Windows 10 and Windows 11 x64 on Linux. It
uses Clang, LLD and the LLVM runtime libraries. It uses no MinGW file and no
Microsoft SDK, CRT or Visual Studio file. At run time, the programs use only
DLLs that are part of Windows.

## Use

```sh
toolchain/windows/build.py                # build the sysroot and the engine
toolchain/windows/build.py sysroot test   # build the sysroot and run its tests
```

These commands need Clang 23, LLD 23, the LLVM tools, CMake, Ninja and Python
3.11 or later. The tests also need Wine. With `--container`, each command does the same
in a pinned container and needs only Podman or Docker and Python. It builds the image from [`Containerfile`](Containerfile), which
pins Arch Linux by digest and its packages by archive date.

The engine is in `_build/_game/bin_dbg`, with the two DLLs that it needs. The
script uses the CMake preset `windows-r5-vulkan` as a unity build. When the
sysroot is there, you can use that preset directly. Without the unity build, a
cold build takes several times longer, but a small change compiles faster:

```sh
cmake --preset windows-r5-vulkan -DXRAY_UNITY_BUILD=OFF
cmake --build --preset windows-r5-vulkan --parallel 4
ctest --preset windows-r5-vulkan    # under Wine
```

`tools/package_windows_build.sh` packs the finished build with our gamedata
archive, a README and the licence texts of all included software. If you link
another library into the engine, add it to `tools/collect_licenses.py`.

To compile another program with the sysroot:

```sh
clang++ --config=_build/windows/sysroot/xray-windows.cfg -std=c++26 program.cpp -o program.exe
```

### Downloads and offline builds

`build.py` downloads three files: the LLVM source from the official LLVM release,
and SDL 3.4.22 as source and as `SDL3.dll` from libsdl.org. It stores them in `~/.cache/xray-monolith/downloads`, or in
`$XDG_CACHE_HOME/xray-monolith/downloads`. To use a different folder, set
`XRAY_DOWNLOAD_CACHE`. The script checks the SHA-256 of a file before each use
and downloads only a file that is missing. When the files are there, the build
needs no network. The container route also needs its image, which it builds one
time.

You can also download the files by hand, from any mirror. The hash decides.

## Contents

| Path | Contents |
| --- | --- |
| `xray-windows.cfg` | All compiler and linker flags, as a Clang configuration file |
| `xray-windows.manifest` | UTF-8 narrow strings and long paths. Every program gets it |
| `sysroot/include`, `sysroot/src` | C headers, startup code, and the POSIX functions that the engine uses |
| `sysroot/def` | The functions that we import from `ucrtbase.dll`, `kernel32.dll` and `ws2_32.dll` |
| `reference` | Documented values of the Windows API, used only by the checks |
| `tests` | Programs that run under Wine |

## Windows versions

The minimum is Windows 10 version 1903, build 18362. Older versions ignore the
UTF-8 setting in the manifest, so programs stop there with a message. All
functions in `sysroot/def` exist in that version and in Windows 11.

## Checks

`build.py test` needs no Windows computer. Wine tolerates some faults that end a
program on Windows, so static checks and special tests look for them:

| Fault on Windows | Check |
| --- | --- |
| A wrong structure size, member offset or constant | `static_assert` against `reference/layouts.tsv` and `constants.tsv` |
| An import that an old Windows version does not have | Every import is in `reference/exports.tsv`, with its first Windows version |
| A mathematical function works in some calls only, because it is inline in `math.h` | Every function of `math.h` is in a library, and `math` calls it |
| `free()` of a block from `_aligned_malloc()` | Headers do not declare `aligned_alloc`. `allocation_check.c` tags blocks and stops the program |
| An uncaught exception does not reach the terminate handler | `crash throw`, `crash throw-thread`, `crash noexcept` |
| No crash report after a stack overflow | `crash stack`, `crash stack-thread`, and an unwind entry for every function that moves the stack pointer |
| `signal()` handlers never see a hardware fault | `crash signal`, `crash signal-thread` |
| `thread_local` objects of the main thread outlive static objects | `exit_order` |
| `sem_post()` uses a semaphore that a waiter has destroyed | `semaphore` |
| Buffered output lost at exit | `exit_output` ends the process before `ucrtbase.dll` can write its buffers |
| A file from MinGW or another unknown source | The origin of every header and every linker input |

An earlier version of these files passed 75 of 75 tests on Windows Server 2022
and Windows Server 2025. No test ran on Windows 10 or Windows 11 x64.

## Origin and licences

| Files | Origin | Licence |
| --- | --- | --- |
| `sysroot/src/chkstk.S` | LLVM's compiler-rt, with unwind directives added | Apache-2.0 with LLVM exceptions |
| `sysroot/src/thread_exit.c` | Follows `cxa_thread_atexit.cpp` in LLVM's libc++abi | Apache-2.0 with LLVM exceptions |
| Other files in `sysroot`, `tests`, `build.py` | Written for this project | The same as this repository |
| libc++, libc++abi, libunwind, compiler-rt builtins | LLVM 23.1.8 source, not stored here | Apache-2.0 with LLVM exceptions |
| SDL3 | Official release, not stored here | Zlib |
| `reference/layouts.tsv` | Sizes and offsets that `rustc` computed from the `windows-sys` 0.101.0 crate | Facts only. The crate is MIT or Apache-2.0 |
| `reference/constants.tsv` | Values from the same crate and from Microsoft Learn | Facts only |
| `reference/exports.tsv` | Function names and versions from Microsoft Learn. 12 functions are not documented, and come from published export lists | Facts only |

The other headers and sources were written by an AI agent from public
documentation of the Windows API, the Windows x64 ABI and the C library. They
declare only what this project uses. Two groups follow a convention that other
toolchains share, because LLD and Windows expect it:

- `crt0.c` uses the section and symbol names of Microsoft's and GCC's startup
  code: `.CRT$XL*`, `_tls_used`, `__CTOR_LIST__`, `__main`.
- `setjmp.S` saves the registers that the ABI lists as non-volatile. `seh.c`
  uses the exception code of LLVM's libunwind and a function name that LuaJIT
  imports.

A review compared the first two files with LLVM. No file was compared with
MinGW-w64 or Microsoft sources, because neither may be downloaded here.

## How the engine uses it

`_WIN32` is defined, as with every compiler for Windows. The CMake option
`XRAY_BUILD_PORTABLE_WINDOWS` also defines `XRAY_PORTABLE_WINDOWS`, which selects
the engine's portable code (SDL3, Vulkan, POSIX functions) where `_WIN32` alone
would select `windows.h`. Use this pattern in engine code:

```cpp
#if defined(_WIN32) && !defined(XRAY_PORTABLE_WINDOWS)  // needs the Windows SDK
#if defined(_WIN32)                                     // behaviour of Windows
```

If new engine code needs a C or POSIX function that is missing, add it to
`sysroot/include` and `sysroot/src`. Do not make a function inline in `math.h`:
libc++ uses `__builtin_ldexpf`, and Clang turns it into a call to `ldexpf`. If the
code needs a Windows function, also add the function to `sysroot/def` and
`reference/exports.tsv`.

## When you change the LLVM version

1. Change `LLVM_VERSION` and the hash in `build.py`, and the date in `Containerfile`.
2. Compare `CONFIG_SITE` with `libcxx/include/__config_site.in`.
3. Compare the source lists in `build.py` with LLVM's `CMakeLists.txt` files.
4. If `build.py` reports that `locale.cpp` has changed, check its Windows branches again.
5. Check if libc++abi compiles `__cxa_thread_atexit` for Windows, and destroys the objects of the main thread before static objects. If it does, delete `thread_exit.c`.
6. Check the libunwind flags `_LIBUNWIND_REMEMBER_HEAP_ALLOC` and `-fms-extensions`.
7. Check if Clang still calls `___chkstk_ms` for large stack frames (`chkstk.S`).
8. Check if the `windows-itanium` target keeps its unwind tables. If it does, use that target.
9. Run `build.py --container sysroot test`.
