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

Later the same day, three ways to speed the modules up were tried. With the first
one, a cold `-O3` build with modules is as fast as unity: 111 against 115
seconds in the same session, with rounds that differ more than that. At `-O0`, unity still wins. See "Three ways to make modules faster".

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

## Three ways to make modules faster

All three were tried on 28 December. The machine was about 1.5 times slower than
the night before, so every build was measured again, in turn, and the numbers of this
section must not be mixed with the tables above.

| Wall seconds, `-O3` | Unity | Modules | 1. Grouped | 2. Templates | Precompiled header |
| --- | --- | --- | --- | --- | --- |
| Cold | 115 | 162 | 111 | 155 | 199 |
| One `.cpp` | 45 | 1.5 | 19 | – | 1.4 |
| Header with 3 users | 73 | 3.9 | 43 | – | 3.5 |
| `inventory_item.h` | 79 | 83 | 64 | – | 154 |
| `_vector3d.h` | 105 | 134 | 96 | – | 183 |
| Cold, CPU seconds | 374 | 626 | 420 | 598 | 781 |
| Cold, busy cores of 4 | 3.2 | 3.9 | 3.8 | 3.9 | 3.9 |

| Wall seconds, `-O0` | Unity | Modules | 1. Grouped | 2. Templates | Precompiled header |
| --- | --- | --- | --- | --- | --- |
| Cold | **40** | 109 | 51 | 113 | 162 |
| One `.cpp` | 15 | 1.3 | 6 | – | 1.2 |
| Header with 3 users | 22 | 2.2 | 14 | – | 1.9 |
| `inventory_item.h` | 23 | 51 | 24 | – | 101 |
| `_vector3d.h` | 29 | 81 | 39 | – | 127 |

| Repeat clean build, `-O3`, nothing changed | Seconds |
| --- | --- |
| Unity with ccache | 1.9 |
| Modules with ccache alone | 147 |
| Modules with ccache and 3. | 17 |
| Modules with ccache, 1. and 3. | **6.9** |

Clang 23.1.8, 4 cores, 4 jobs, target `xrEngine`, linking included. Only the last table uses a cache.
Cold: mean of 3 rounds, but 6 for unity and grouped modules at `-O3`, and 2 for templates and the precompiled header. Edits: mean of 2 rounds at `-O3` and
1 at `-O0`, with "one `.cpp`" the mean of the same three files as above. Repeat builds: mean of 3 rounds, 5 for the
last row. Idea 2 was not measured for edits. Within a build, cold times varied by up to 28% between rounds, because
the speed of the machine changed. At `-O3` the grouped build was 2% to 12% faster than unity in 5 of the 6 rounds and 7% slower in one.

### 1. Group the files that import modules

`XRAY_UNITY_BUILD=ON` with `XRAY_MODULE_GROUP=100`. CMake leaves files that import
modules out of a unity build, so `group.py` writes the grouped files: all imports of
100 sources first, then the sources. It uses the targets, the exceptions and
the batch sizes of the unity build, but at most 100 files.

- It works for 1,545 sources without a change to them, and all 63 tests pass at `-O0` and `-O3`.
- A cold `-O3` build takes 111 seconds: 32% less than plain modules, and level with unity. At `-O0`, it takes 28% more than unity.
- The compiler does more work than for unity (420 CPU seconds against 374),
  because the modules and the scan come on top. It keeps the four cores busier, because
  unity ends with a few large files.
- An edit in one `.cpp` compiles its group again. So this suits CI and release builds, and
  plain modules suit daily work.
- At `-O3` the code is like unity's: functions inline across the files of a
  group, and the program has 1.7% fewer instructions than unity's and 8% more than that of plain modules.
- For a fair comparison, unity was also built with xrGame in batches of 100 instead of 330 (2 cold builds, 1 edit of two files). A cold `-O3` build took the same time (98 seconds next to 99), and an edit in one xrGame `.cpp` 21 seconds instead of 62. So the faster edits of grouped modules come from the smaller groups, not from modules.

### 2. Compile common templates once

A `-ftime-trace` build shows what repeats: 86 of 715 compile seconds go to templates
that another file has instantiated already. It is spread over 37,000 names. The 10 most expensive
hold 19 seconds, and most of those are small functions such as `std::distance`.

- `XRAY_MODULES_COMMON_TEMPLATES=ON` instantiates 30 of the most repeated classes in the
  module units: vectors, strings and the planner classes. At `-O0` the files get 6 seconds
  cheaper and the modules 5 seconds dearer, so nothing is left.
- At `-O3` a cold build gets about 7% shorter, but it changes the program: 3,253 functions inline
  something else than before. The planners' `add_actions()` shrink to a tenth, because calls that were
  inlined stay calls. That buys build time with run time, so it should stay off.
- The game links with this option, but 9 of the small test programs do not: the module object now holds code
  that needs all of xrCore.
- Clang has a switch for all inline functions, `-fmodules-codegen`. The files got 5%
  cheaper at `-O0` and the modules lost it again. The program did not link: 546
  functions of `std` and of templates were missing.

### 3. Cache the module units

`XRAY_MODULE_CACHE=ON`. `module_cache.py` runs the compiler for the module units and keeps the module,
the object and the dependency file. The key is the compiler, the command, the source, all
included files and all imported modules, by content.

- It is needed more than expected. At `-O3`, Clang 23.1.8 writes a different `std` module on each
  run (at `-O0` it does not). Every file imports it, so ccache alone misses
  nearly everything in a repeat build at `-O3`. The earlier "all 1,844 hits" was at `-O0`. With this option, the build compiles `std`
  through the cache too.
- After every file of the tree was touched, all units still hit. After an edit of
  `BreakableObject.h`, the program from the cache and the one from a build without any cache were the
  same to the byte, and so was the program after the edit was undone.
- A repeat build of the unity build stays faster, because it has no modules to restore in order and
  nothing to scan.

### What follows

Grouping brings the cold `-O3` build level with unity, not ahead of it. Unity still wins at
`-O0` and with a warm cache, which CI restores for each run. So CI gains nothing from modules
today. The gain is in daily work: with plain modules and `XRAY_MODULE_CACHE`, a `.cpp`
edit takes 1 to 2 seconds instead of 45, and a widely used header a quarter to a half less than with the precompiled header.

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
| CMake does not put sources that import modules into a unity build | CMake 4.5. Solved here with `XRAY_MODULE_GROUP` |
| GCC 16.2.1 loses the virtual table of a class that one module declares and another one defines | GCC. The game compiles and does not link. Example in `tools/modules_experiment/gcc_vtable` |
| GCC 16.2.1: "recursive lazy load", "Bad file data" | GCC. `-fno-module-lazy` avoids it |
| GCC 16.2.1 crashes when ODE repeats glibc's `uint` | GCC. Avoided |
| Clang 23.1.8 does not run the initializer of a module's inline variable before the importer's own globals | Clang. Avoided: no such variable is left. Example in `tools/modules_experiment/clang_inline_init` |
| ccache 4.14.4 caches the files that import modules, but not the 272 module units | Solved here with `XRAY_MODULE_CACHE` |
| Clang 23.1.8 writes a different `std` module on each run at `-O3`, so ccache misses every file that imports it | Clang. Solved here: `std` goes through the cache too |
| clangd | Works: clangd 23.1.8 reads the modules of the last build and checks `Inventory.cpp` without an error. Its own `--experimental-modules-support` crashes |
