#!/usr/bin/env python3
"""group.py <output> <list of sources>: writes one file that includes several sources that import modules.

CMake leaves files that import modules out of its unity builds. C headers must
come before the first import, so the file repeats all of them, and all imports,
at its start.
"""
import pathlib
import re
import sys

output, listing = map(pathlib.Path, sys.argv[1:])
sources = listing.read_text().split("\n")
system, macros, imports, body, prelude = [], [], [], [], "xrModules.h"
for source in filter(None, sources):
    text = pathlib.Path(source).read_text(encoding="latin-1")
    # The generated block. A line inside it never ends a condition.
    block = re.search(r"#ifdef XR_MODULES\r?\n(.*?)#endif", text, re.S)
    own = []
    for line in (block[1] if block else "").splitlines():
        if line.startswith("#include <"):
            system.append(line)
        elif line.startswith('#include "macros/'):
            macros.append(line)
        elif line.startswith("import "):
            imports.append(line)
        elif name := re.match(r"#define (\w+)", line):
            own.append(f"#undef {name[1]}")
        elif line == '#include "xrPrelude.h"':
            prelude = "xrPrelude.h"
    body += [f'#include "{source}"', *own]
unique = lambda lines: list(dict.fromkeys(lines))
result = "\n".join([*sorted(set(system)), f'#include "{prelude}"', *unique(macros), *sorted(set(imports)), *body, ""])
if not output.exists() or output.read_text(encoding="latin-1") != result:
    output.write_text(result, encoding="latin-1")
