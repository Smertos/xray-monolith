#!/usr/bin/env python3
"""audit.py BUILD_DIR... : classify every header (ninja deps log / .d files) and
every linked file (lld map + /verbose log) by origin; list anything unexpected."""
import sys, os, subprocess, re, collections, glob
H=os.path.expanduser("~")
rules=[("LLVM compiler headers","/usr/lib/llvm-20/"),("LLVM source",H+"/w/llvm/"),("LLVM patched copy / generated",H+"/w/rt/include/"),("LLVM patched copy / generated",H+"/w/rt/patched/"),("LLVM runtime libs",H+"/w/rt/lib/"),
 ("own sysroot",H+"/w/proto/"),("own import lib",H+"/w/imp/"),("SDL3 headers",H+"/dl/sdl/include/"),("engine build output",H+"/w/eng/"),("engine build output",H+"/w/xray/_build/"),("LuaJIT build",H+"/w/lj/"),("LuaJIT build",H+"/w/lj2/"),("OpenAL Soft source/build",H+"/w/oals/"),("OpenAL Soft source/build",H+"/w/oalb/"),("engine repo",H+"/w/xray/"),("SDL3 headers",H+"/w/sdlsrc/"),("test objects",H+"/out/"),("test objects",H+"/w/dev/"),("test objects",H+"/w/t/")]
seen=collections.defaultdict(set); bad=set()
done=set()
def add(p,b):
    if (p,b) in done: return
    done.add((p,b))
    p=os.path.realpath(p if os.path.isabs(p) else os.path.join(b,p))
    for n,r in rules:
        if p.startswith(os.path.realpath(r)+("/" if r.endswith("/") else "")): seen[n].add(p); return
    bad.add(p)
for b in sys.argv[1:]:
    b=os.path.abspath(b)
    if os.path.exists(b+"/build.ninja"):
        for l in subprocess.run(["ninja","-C",b,"-t","deps"],stdout=subprocess.PIPE,text=True).stdout.splitlines():
            if l[:4]=="    ": add(l[4:],b)
    for d in glob.glob(b+"/**/*.d",recursive=True):
        for p in re.split(r"(?<!\\)\s+",open(d).read().replace("\\\n"," "))[1:]:
            if p and not p.endswith(":"): add(p.replace("\\ "," "),b)
    for d in glob.glob(b+"/**/*.link.log",recursive=True):
        for m in re.finditer(r"(?:Reading|Loaded) (.+?)(?:\(| for |$)",open(d,errors="replace").read(),re.M): add(m.group(1).strip(),b)
for k,v in sorted(seen.items()): print(f"{len(v):6} {k}")
ms=[p for v in seen.values() for p in v if re.search(r"/sdk/(libraries|include/dxsdk|include/Windows\.h|include/DPlay)",p) or (p.endswith(".lib") and "/xray/" in p and "_build" not in p)]
print("UNEXPECTED files:",len(bad)); [print("  ",p) for p in sorted(bad)[:40]]
print("Repo files of Microsoft SDK origin used:",len(ms)); [print("  ",p) for p in sorted(ms)[:20]]
