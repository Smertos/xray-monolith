# Tools of the C++ modules experiment

The build uses three of these scripts:

- `group.py` writes the grouped sources (`XRAY_UNITY_BUILD=ON` with
  `XRAY_MODULE_GROUP=100`).
- `module_cache.py` caches the module units (`XRAY_MODULE_CACHE=ON`).
- `common_templates.py` puts the instantiations into the module units that
  `XRAY_MODULES_COMMON_TEMPLATES=ON` compiles. Run it after `gen.py`.

The others planned the modules and rewrote the headers and sources of this
branch. They are here so that nothing is lost, not as maintained tools: the
paths in them are those of one machine (`/home/claude`, `/root/w`).

Order: `scan` (include trees), `an` (graph), `cover`, `refs` and `ool` (which
file uses which declaration, with libclang), `graph3`, `mac` (macros), `mz`
(which header goes to which module), `gen` (writes the tree). `fixes` holds the
exceptions. The last run used `XR_LAM=40 XR_EXPORT=1 python3 gen.py`.

- `gran`: how many files an edit of one header rebuilds.
- `cold.sh`, `inc`: the time measurements.
- `cmpfn`: compares the machine code of two programs, function by function.
- `mdiff`: compares the value of each macro in two builds.
- `trace`: which templates a `-ftime-trace` build instantiates in many files.
- `gcc_vtable`: GCC 16.2.1 loses the virtual table of a class that one module
  declares and another one defines. The program does not link.
- `clang_inline_init`: Clang 23.1.8 does not run the initializer of a module's
  inline variable before the importing file's own. The program prints
  `0.000000 1.000000`; both should be 1.
