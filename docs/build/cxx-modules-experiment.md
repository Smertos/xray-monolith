# The whole project in C++ modules (December 2026)

An experiment, not for merging. Question: how well does the project build when
all of our own code uses named modules and `import std`, without a unity build,
a precompiled header or ccache?

Answer: better than with the precompiled header, and worse than as a unity build.
With Clang, a cold build with modules takes 20% to 26% less time than with the
precompiled header, and 40% to 180% more than the unity build. After a change
in one `.cpp`, modules and the precompiled header both need about 1 second, and
the unity build 9 to 51 seconds at `-O3`. GCC 16 compiles everything but does not link, because of a
compiler bug.

## What was converted

- 1,575 of our 1,578 sources that go into the game import modules. 270 modules hold 1,861 of
  our headers and the headers of luabind, ODE, Dear ImGui, Vulkan and
  fastdelegate. All use `import std.compat`.
- Not converted: the 3 sources of xrImageCodec and xrR5LinuxTracer that do not use the engine,
  the tests, and vendored code. Of the compile time, 90% is in converted code and 10% in vendored code.
- The headers stay the only source. A module unit includes its headers inside
  `export extern "C++" { … }`, and `XR_MODULES` switches the includes off that a
  module replaces. Without `XRAY_MODULES=ON`, the tree builds as before.
- A script chose the modules from the include graph, because the headers have
  almost no cycles. It joins headers that the same sources use.

## Measurements

Wall seconds at `-O0`:

| | Unity | Precompiled header | Modules |
| --- | --- | --- | --- |
| Cold | 25 | 94 | 69 |
| One `.cpp` | 9.4 | 0.8 | 0.9 |
| Header with 3 users | 12.2 | 1.1 | 1.4 |
| `inventory_item.h` | 16 | 63 | 33 |
| `_vector3d.h` | 21 | 85 | 52 |
| Cold, CPU seconds | 84 | 368 | 264 |
| Cold, busy cores of 4 | 3.4 | 3.9 | 3.8 |

Wall seconds at `-O3`:

| | Unity | Precompiled header | Modules |
| --- | --- | --- | --- |
| Cold | 72 | 129 | 102 |
| One `.cpp` | 33.5 | 0.9 | 1.2 |
| Header with 3 users | 55.3 | 2.2 | 2.7 |
| `inventory_item.h` | 60 | 103 | 61 |
| `_vector3d.h` | 76 | 122 | 89 |
| Cold, CPU seconds | 230 | 506 | 396 |
| Cold, busy cores of 4 | 3.2 | 3.9 | 3.9 |

Clang 23.1.8, 4 cores, 4 jobs, no ccache, target `xrEngine`, linking included.
The builds ran in turn on the same machine, with nothing else running. Cold: mean of 3
rounds at `-O0`, 2 at `-O3`. Edits: mean of 2 rounds, but `Inventory.cpp` at `-O3` has only one. An edit adds a declaration. "One `.cpp`" is the mean of three
files, and the headers are `BreakableObject.h` (3 users), `inventory_item.h` and
`_vector3d.h`.

Where the time of the cold module build goes at `-O0`: our sources 68%, module
units 13%, vendored code 9%, dependency scan 9%, linking the rest.

Granularity decides the price of a header edit. With 71 modules of up to 5,000
lines, the edit of `BreakableObject.h` rebuilt 584 files in 23 seconds. With 270
modules it rebuilds 24 files in under 2 seconds, and the cold build stays the same.
A widely used header still rebuilds what it rebuilds today.

## The compiled program

At `-O3`, 54,380 of the 56,346 functions that the module build and the
precompiled build share are the same, and the total number of instructions differs by 0.06%.
The others differ in inlining and register choice. All 63 tests pass at `-O0` and at
`-O3`, and the unity and precompiled builds of this branch pass all 64. (`native_r5_contract` checks include directories, so the module build leaves it out. `r5_vulkan_device` was not run.) The game itself was not started, and Windows was not built with modules.

Two mistakes would have cost speed or correctness without a compiler error:

- An exported constant that is not `inline` gives its module an initializer. Every
  importing file then calls it, and Clang no longer computes the file's own
  tables at compile time. All such constants are `inline` here.
- `math.h` after an import defines `M_PI` as a double again. One function of
  `CCar` then used another precision. `tools/modules_experiment/mdiff.py` looks for this.

## What is in the way

| Blocker | State |
| --- | --- |
| Macros are not exported | Ours, solved: macro-only headers |
| Windows C headers with `static` functions break `import std` | Ours, solved: #146 |
| R4 needs the normal headers | Not a blocker: the same headers serve both |
| Precompiled header and `import` in one file | Not a blocker: a module build has no precompiled header |
| Header units in CMake | Not needed: named modules cover everything |
| Constants, `static` functions and anonymous namespaces in headers | Ours, solved here |
| CMake does not put sources that import modules into a unity build | CMake 4.5 |
| GCC 16.2.1 loses the virtual table of a class that one module declares and another one defines | GCC. The game compiles and does not link. Example in `tools/modules_experiment/gcc_vtable` |
| GCC 16.2.1: "recursive lazy load", "Bad file data" | GCC. `-fno-module-lazy` avoids it |
| GCC 16.2.1 crashes when ODE repeats glibc's `uint` | GCC. Avoided |
| Clang 23.1.8 does not run the initializer of a module's inline variable before the importer's own globals | Clang. Avoided: no such variable is left. Example in `tools/modules_experiment/clang_inline_init` |
| ccache | Mostly solved: 4.14.4 caches the files that import modules (all 1,844 hits in a second cold build, 22 s instead of 90 s), and a changed header misses as it must. It does not cache the 272 module units |
| clangd | Works: clangd 23.1.8 reads the modules of the last build and checks `Inventory.cpp` without an error. Its own `--experimental-modules-support` crashes |
