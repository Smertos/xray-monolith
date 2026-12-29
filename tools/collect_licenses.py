#!/usr/bin/env python3
"""Collect the licence texts of all software in an R5 build.

  collect_licenses.py OUTPUT_DIR windows|linux

windows needs _build/windows, which toolchain/windows/build.py makes. linux needs
/usr/share/licenses of Arch Linux, for the libraries that are copied from the system.
"""

from pathlib import Path
import re
import shutil
import sys

REPO = Path(__file__).resolve().parent.parent
TEXTS = REPO / "tools/licenses"
VENDORED = REPO / "src/3rd party"
WINDOWS = REPO / "_build/windows"

# Name, licence, files. A source file stands for its first comment, which holds the licence.
COMPONENTS = [
    ("Creative Labs OpenAL device list", "BSD-3-Clause", [REPO / "src/xrSound/OpenALDeviceList.cpp"]),
    ("CxImage", "Zlib-style", [VENDORED / "cximage/license.txt"]),
    ("Dear ImGui", "MIT", [TEXTS / "imgui.txt"]),
    ("DirectX Shader Compiler", "NCSA, MIT, Microsoft", [VENDORED / f"dxc/LICENSE-{part}.txt" for part in ("LLVM", "MIT", "MS")]),
    ("fast_dynamic_cast", "MIT", [VENDORED / "fast_dynamic_cast/fast_dynamic_cast.hpp"]),
    ("giflib", "MIT", [TEXTS / "giflib.txt"]),
    ("libjpeg", "IJG", [REPO / "sdk/include/jpeg/README"]),
    ("libogg", "BSD-3-Clause", [TEXTS / "ogg.txt"]),
    ("libtheora", "BSD-3-Clause", [TEXTS / "theora.txt"]),
    ("libvorbis", "BSD-3-Clause", [TEXTS / "vorbis.txt"]),
    ("lua-marshal", "MIT", [VENDORED / "lua-extensions/lmarshal.c"]),
    ("luabind", "MIT", [VENDORED / "luabind/luabind.hpp"]),
    ("LuaFileSystem", "MIT", [TEXTS / "lfs.txt"]),
    ("LuaJIT and Lua", "MIT", [TEXTS / "luajit.txt"]),
    ("LuaPanda", "BSD-3-Clause", [TEXTS / "luapanda.txt"]),
    ("LuaSocket", "MIT", [TEXTS / "luasocket.txt"]),
    ("LZO and minilzo", "GPL-2.0-or-later", [REPO / "src/xrCore/third_party/minilzo/minilzo.h", TEXTS / "GPL-2.0.txt"]),
    ("Open Dynamics Engine", "BSD-3-Clause", [TEXTS / "ode-bsd.txt"]),
    ("OpenAL Soft", "LGPL-2.0-or-later, BSD-3-Clause", [TEXTS / "LGPL-2.0.txt", TEXTS / "openal-soft-bsd.txt"]),
    ("robin_hood", "MIT", [VENDORED / "robin_hood/robin_hood.h"]),
    ("stb", "MIT or public domain", [VENDORED / "stb/LICENSE"]),
    ("TinyXML", "Zlib", [REPO / "src/xrXMLParser/tinyxml.h"]),
    ("volk", "MIT", [VENDORED / "volk/LICENSE.md"]),
    ("Vulkan headers", "Apache-2.0 or MIT", sorted((VENDORED / "vulkan-headers/LICENSES").iterdir())),
    ("Vulkan Memory Allocator", "MIT", [VENDORED / "vulkan-memory-allocator/LICENSE.txt"]),
    ("X-Ray engine", "GSC Game World, non-commercial", [REPO / "License.txt"]),
]
SYSTEMS = {
    "windows": [
        ("LLVM libc++, libc++abi, libunwind, compiler-rt", "Apache-2.0 WITH LLVM-exception", sorted(WINDOWS.glob("llvm-*/LICENSE.TXT"))),
        ("OpenSSL", "OpenSSL and SSLeay", [TEXTS / "openssl.txt"]),
        ("SDL3", "Zlib", [WINDOWS / "sdl3/LICENSE.txt"]),
    ],
    "linux": [
        ("OpenSSL", "Apache-2.0", [Path("/usr/share/licenses/openssl/LICENSE.txt")]),
        ("SDL3", "Zlib", [Path("/usr/share/licenses/sdl3/LICENSE")]),
        ("Tracy", "BSD-3-Clause", [VENDORED / "tracy/LICENSE"]),
    ],
}


def text_of(path: Path) -> str:
    data = path.read_bytes()
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = data.decode("cp1252")
    text = text.replace("\r\n", "\n")
    if path.suffix in (".c", ".cpp", ".h", ".hpp"):
        comment = re.match(r"\s*(/\*.*?\*/|(?://[^\n]*\n|\s*\n)+)", text, re.S)
        if not comment or "opyright" not in comment[1] or not re.search("permission|redistribut", comment[1], re.I):
            sys.exit(f"collect_licenses: no licence in the first comment of {path}")
        text = comment[1] + "\n"
    return text


def main() -> int:
    if len(sys.argv) != 3 or sys.argv[2] not in SYSTEMS:
        print(__doc__, file=sys.stderr)
        return 2
    output = Path(sys.argv[1])
    components = COMPONENTS + SYSTEMS[sys.argv[2]]
    shutil.rmtree(output, ignore_errors=True)
    output.mkdir(parents=True)
    index = ["Licences of the software in this build", ""]
    for name, licence, files in sorted(components, key=lambda item: item[0].lower()):
        if not files:
            sys.exit(f"collect_licenses: no licence text for {name}")
        file = re.sub(r"[^A-Za-z0-9]+", "-", name).strip("-") + ".txt"
        (output / file).write_text("\n\n".join(text_of(path) for path in files), encoding="utf-8")
        index += [f"{name}: {licence}", f"    {file}"]
    index += ["", "This software is based in part on the work of the Independent JPEG Group.",
              "OPCODE - Optimized Collision Detection, Copyright (C) 2001 Pierre Terdiman.",
              "PPMd, distributed to the public domain by Dmitry Shkarin.",
              "FastDelegate by Don Clugston.",
              "The complete source code, also of the LGPL and GPL parts, is at",
              "https://github.com/Smertos/xray-monolith", ""]
    (output / "INDEX.txt").write_text("\n".join(index), encoding="utf-8")
    print(f"{output}: licences of {len(components)} components")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
