#!/usr/bin/env python3
"""Shows how many pixels per thread the R5 pixel shaders get on Intel Iris Xe.

Mesa's compiler for that chip runs on any computer, because the GPU is a stub.
docs/profiling.md, "Pixels per thread on Intel", tells how to build it. The exit
status is 1 if a shader of REQUIRED does not fit into 16 pixels per thread.

    tools/r5_shader_width.py MESA_PREFIX path/to/xray_r5_core_tests
"""

import os
import re
import subprocess
import sys
from pathlib import Path

# Draw and light the opaque world. The registers of the first two are almost used up.
REQUIRED = {"ps_solid", "ps_cutout", "ps_deferred", "ps_near_leaf", "ps_cutout_depth"}
ALDER_LAKE_GT2 = "0x46a6"


def main() -> int:
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    mesa, tests = (Path(argument).resolve() for argument in sys.argv[1:])
    stub = next(mesa.rglob("libintel_noop_drm_shim.so"), None)
    driver = next(mesa.rglob("intel_icd.*.json"), None)
    if not stub or not driver or not tests.is_file():
        sys.exit("Missing the stub GPU, the Vulkan driver or the test program")
    # The first test that has a device creates every pipeline of the game. The stub
    # draws nothing, so the test then fails, which does not matter here.
    run = subprocess.run(
        [tests, "R5VulkanDeviceTests"], cwd=tests.parent, check=False,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
        env=os.environ | {
            "LD_PRELOAD": str(stub), "VK_DRIVER_FILES": str(driver),
            "INTEL_STUB_GPU_DEVICE_ID": ALDER_LAKE_GT2, "INTEL_DEBUG": "fs",
            "MESA_SHADER_CACHE_DISABLE": "1", "R5_TEST_PART": "1/60"})

    entry = re.compile(r"decl_function (\w+) \(\) \(entrypoint\)")
    result = re.compile(r"SIMD(\d+) shader: (\d+) instructions.* (\d+:\d+) spills:fills, (\d+) sends")
    shaders: list[tuple[str, dict[int, str]]] = []
    for line in run.stdout.splitlines():
        if line.startswith("NIR (SSA form) for fragment shader"):
            shaders.append(("", {}))
        elif shaders and not shaders[-1][0] and (match := entry.match(line)):
            shaders[-1] = (match[1], shaders[-1][1])
        elif shaders and (match := result.match(line)):
            shaders[-1][1][int(match[1])] = f"{match[2]:>5} {match[4]:>5} {match[3]:>7}"

    missing = set(REQUIRED)
    failed = False
    print("pixels instructions sends spills shader")
    for name, widths in shaders:
        if not name.startswith("ps_"):
            continue
        widest = max((width for width in widths if width <= 16), default=0)
        narrow = name in REQUIRED and widest < 16
        failed = failed or narrow
        missing.discard(name)
        print(f"{widest:>6} {widths.get(widest, '')} {name}{'  <- needs 16' if narrow else ''}")
    if missing:
        sys.exit(f"Not compiled: {', '.join(sorted(missing))}\n{run.stdout[-2000:]}")
    return failed


if __name__ == "__main__":
    sys.exit(main())
