# Windows toolchain

This folder cross-compiles Windows 10 and Windows 11 x64 programs on Linux. It
uses Clang, LLD and the LLVM runtime libraries. It uses no MinGW file and no
Microsoft SDK, CRT or Visual Studio file. At run time, the programs use only
DLLs that are part of Windows.

## Use

```sh
toolchain/windows/build.py                # build the sysroot
toolchain/windows/build.py sysroot test   # build it and run its tests
```

These commands need Clang 23, LLD 23, the LLVM tools, Ninja and Python 3.11 or
later. The tests also need Wine. With `--container`, each command does the same
in a pinned container and needs only Podman or Docker and Python. It builds the image from [`Containerfile`](Containerfile), which
pins Arch Linux by digest and its packages by archive date.

The result is `_build/windows/sysroot`. To compile a program with it:

```sh
clang++ --config=_build/windows/sysroot/xray-windows.cfg -std=c++26 program.cpp -o program.exe
```

### Downloads and offline builds

`build.py` downloads one file, the LLVM source archive, from the official LLVM
release. It stores the file in `~/.cache/xray-monolith/downloads`, or in
`$XDG_CACHE_HOME/xray-monolith/downloads`. To use a different folder, set
`XRAY_DOWNLOAD_CACHE`. The script checks the SHA-256 of the file before each use
and downloads only a file that is missing. When the file is there, the build
needs no network. The container route also needs its image, which it builds one
time.

You can also download the file by hand, from any mirror. The hash decides.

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
UTF-8 setting in the manifest. All functions in `sysroot/def` exist in that
version and in Windows 11.

## Checks

`build.py test` needs no Windows computer. Wine tolerates some faults that end a
program on Windows, so static checks and special tests look for them:

| Fault on Windows | Check |
| --- | --- |
| A wrong structure size, member offset or constant | `static_assert` against `reference/layouts.tsv` and `constants.tsv` |
| An import that an old Windows version does not have | Every import is in `reference/exports.tsv`, with its first Windows version |
| `free()` of a block from `_aligned_malloc()` | Headers do not declare `aligned_alloc`. `allocation_check.c` tags blocks and stops the program |
| An uncaught exception does not reach the terminate handler | `crash throw`, `crash throw-thread`, `crash noexcept` |
| No crash report after a stack overflow | `crash stack`, `crash stack-thread`, and an unwind entry for every function that moves the stack pointer |
| Buffered output lost at exit | `exit_output` ends the process before `ucrtbase.dll` can write its buffers |
| A file from MinGW or another unknown source | The origin of every header and every linker input |

An earlier version of these files passed 75 of 75 tests on Windows Server 2022
and Windows Server 2025. No test ran on Windows 10 or Windows 11 x64.

## Origin and licences

| Files | Origin | Licence |
| --- | --- | --- |
| `sysroot`, `tests`, `build.py` | Written for this project | The same as this repository |
| libc++, libc++abi, libunwind, compiler-rt builtins | LLVM 23.1.7 source, not stored here | Apache-2.0 with LLVM exceptions |
| `reference/layouts.tsv` | Sizes and offsets that `rustc` computed from the `windows-sys` 0.101.0 crate | Facts only. The crate is MIT or Apache-2.0 |
| `reference/constants.tsv` | Values from the same crate and from Microsoft Learn | Facts only |
| `reference/exports.tsv` | Function names and versions from Microsoft Learn. 12 functions are not documented, and come from published export lists | Facts only |

The headers are not copies. They were written from public documentation of the
Windows API and of the C library, and they declare only what this project uses.

## When you change the LLVM version

1. Change `LLVM_VERSION` and the hash in `build.py`, and the date in `Containerfile`.
2. Compare `CONFIG_SITE` with `libcxx/include/__config_site.in`.
3. Compare the source lists in `build.py` with LLVM's `CMakeLists.txt` files.
4. Check the text replacement for `locale.cpp`.
5. Check if libc++abi compiles `__cxa_thread_atexit` for Windows. If it does, delete `thread_exit.c`.
6. Check the libunwind flags `_LIBUNWIND_REMEMBER_HEAP_ALLOC` and `-fms-extensions`.
7. Check if Clang still calls `___chkstk_ms` for large stack frames (`chkstk.S`).
8. Check if the `windows-itanium` target keeps its unwind tables. If it does, use that target.
9. Run `build.py --container sysroot test`.
