# C++ modules pilot (December 2026)

Question: do C++ modules make local builds faster, because each header is read
only once? Answer: no. A precompiled header gives the same gain or more, and has
fewer costs. The larger precompiled header of xrGame came out of this work.

## Measurements

Boat VMs with 4 cores, `-O3`, no ccache. Clang 23.1.7, GCC 16.2.1, CMake 4.5.2.
Times are wall seconds.

The pilot target was `xrRenderPC_R5Core`: 24 sources, and headers without macros,
which is the best case for modules. Each number is the best of three interleaved
runs. Runs of the same form differed by up to 10 seconds in cold builds. The
time to scan dependencies and to build the module files is included.

| Form | Clang: cold | one `.cpp` | one header | GCC: cold | one `.cpp` | one header |
| --- | --- | --- | --- | --- | --- | --- |
| Separate headers, as today | 12.7 | 1.8 | 10.2 | 27.1 | 4.4 | 22.7 |
| Precompiled header | 11.7 | 1.4 | 7.8 | 32.1 | 4.2 | 21.9 |
| Unity build (one file) | 24.6 | 25.1 | 23.5 | 54.8 | 52.9 | 51.1 |
| Named modules | 24.3 | 1.9 | 16.3 | 43.2 | 5.1 | 28.8 |
| Named modules and `import std` | 12.8 | 1.3 | 8.9 | 32.8 | 4.3 | 20.8 |

Most compile time is in xrGame: 1399 of about 1640 CPU seconds with Clang. More
than half of that was headers outside its precompiled header. Adding `Actor.h`,
which includes about 400 headers, had this effect with Clang:

| xrGame | Before | After |
| --- | --- | --- |
| Cold | 280 s | 112 s |
| After a change in one header, mean of 2270 changes since 2024, calculated from the Ninja logs | 113 s | 50 s |

GCC gains nothing from a larger precompiled header. It repeats the template
instantiations of the header in each source: 0.38 s for an empty file, and 1.15 s
with the larger header.

## Why not modules

- xrGame needs macros such as `R_ASSERT` and `VERIFY`, and a named module does not
  export macros.
- Header units do export macros. With GCC, a header unit of `StdAfx.h` made a
  sample of xrGame 10% faster. A larger one failed in 8 of 61 files with errors
  such as "recursive lazy load". CMake 4.5 does not support header units.
- ccache 4.14 does not cache GCC compilations that use modules, or the module
  interfaces of Clang.
- The Windows toolchain can build named modules. `import std` fails, because our
  C headers define functions such as `acosl` with internal linkage.
- A precompiled header and an `import` in the same file fail with Clang and
  libc++, which the Windows build uses.
- R4 needs the normal headers, so each module would need a wrapper around them.

clangd was not tested.

## When to look again

All of these must be true:

- CMake supports header units, and GCC compiles xrGame with a header unit that
  contains `Actor.h`.
- ccache caches compilations that use modules.
- Clang with libc++ accepts a precompiled header and an `import` in one file, or
  xrGame no longer needs its precompiled header.

Then compare with the precompiled header first. It is the form to beat.
