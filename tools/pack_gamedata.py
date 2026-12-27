#!/usr/bin/env python3
"""Pack a gamedata directory into a .db archive on any platform.

compressor/xrCompress.exe is a 32-bit Windows program. This script writes the
same format, which CLocatorAPI reads, but stores the files uncompressed.
"""

import fnmatch
from pathlib import Path
import struct
import sys
import zlib

HEADER_CHUNK, DATA_CHUNK, INDEX_CHUNK = 666, 0, 1


def read_ltx(path: Path) -> dict[str, dict[str, str]]:
    sections: dict[str, dict[str, str]] = {}
    for line in path.read_text(encoding="cp1251").splitlines():
        line = line.split(";", 1)[0].strip()
        if line.startswith("["):
            section = sections.setdefault(line.strip("[]"), {})
        elif "=" in line:
            key, value = line.split("=", 1)
            section[key.strip()] = value.strip()
    return sections


def chunk(kind: int, data: bytes) -> bytes:
    return struct.pack("<II", kind, len(data)) + data


def pack(source: Path, ltx: dict[str, dict[str, str]]) -> tuple[bytes, int]:
    excluded = ltx["options"]["exclude_exts"].lower().split(",")
    header = "[header]\r\n" + "".join(f"{k} = {v}\r\n" for k, v in ltx["header"].items())
    archive = chunk(HEADER_CHUNK, header.encode("cp1251"))
    data, index, count = bytearray(), bytearray(), 0
    offset = len(archive) + 8  # of the first file, after the header of its chunk
    for path in sorted(p for p in source.rglob("*") if p.is_file()):
        relative = path.relative_to(source)
        hidden = any(part.startswith(".") for part in relative.parts)
        if hidden or any(fnmatch.fnmatchcase(path.name.lower(), pattern) for pattern in excluded):
            continue
        name = str(relative).replace("/", "\\").lower().encode("cp1251")
        content = path.read_bytes()
        index += struct.pack("<HIII", len(name) + 16, len(content), len(content), zlib.crc32(content))
        index += name + struct.pack("<I", offset + len(data))
        data += content
        count += 1
    return archive + chunk(DATA_CHUNK, bytes(data)) + chunk(INDEX_CHUNK, bytes(index)), count


def main() -> int:
    if len(sys.argv) != 4:
        print("usage: pack_gamedata.py GAMEDATA_DIR SETTINGS.ltx OUTPUT.db0", file=sys.stderr)
        return 2
    source, settings, output = map(Path, sys.argv[1:])
    archive, count = pack(source, read_ltx(settings))
    if not count:
        print(f"pack_gamedata: no files in {source}", file=sys.stderr)
        return 1
    output.write_bytes(archive)
    print(f"{output}: {count} files, {len(archive)} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
