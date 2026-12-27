#!/usr/bin/env python3
"""check-unwind.py EXE MAP : functions that adjust the stack but have no
.pdata entry (these would break exceptions and stack walks)."""
import sys,re,subprocess,bisect
exe,mp=sys.argv[1:3]; base=0x140000000
out=subprocess.run(["llvm-readobj-20","--unwind","--file-headers",exe],capture_output=True,text=True).stdout
base=int(re.search(r"ImageBase: (0x[0-9A-F]+)",out).group(1),16)
r=sorted((int(a,16),int(b,16)) for a,b in re.findall(r"StartAddress: .*?\(?(0x1[0-9A-F]{8})\)?\n\s+EndAddress: .*?\(?(0x1[0-9A-F]{8})\)?",out))
st=[a for a,_ in r]
fn=set()
for l in open(mp,errors="replace"):
    m=re.match(r"\s*0001:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s+(\S.*)$",l)
    if m: fn.add((int(m.group(2),16),m.group(1),m.group(3).strip()))
fn=sorted(fn);
unc=[f for f in fn if not ((i:=bisect.bisect_right(st,f[0])-1)>=0 and r[i][0]<=f[0]<r[i][1])]
# one disassembly pass over .text; look only at the function's own instructions
bad=[]; want={f[0]:f for f in unc}; cur=None
p=subprocess.Popen(["llvm-objdump-20","-d","-j",".text","--no-show-raw-insn",exe],stdout=subprocess.PIPE,text=True,errors="replace")
for l in p.stdout:
    m=re.match(r"\s*([0-9a-f]+):\s+(\S+)\s*(.*)$",l)
    if not m: continue
    ad=int(m.group(1),16)
    if ad in want: cur=want[ad]
    if cur:
        if m.group(2).startswith("push") or (m.group(2).startswith("sub") and m.group(3).rstrip().endswith("%rsp")): bad.append(cur); cur=None
        elif m.group(2)[:3] in ("ret","jmp","int","ud2"): cur=None
print(f"functions {len(fn)}, unwind entries {len(r)}, without entry {len(unc)}, of those touching the stack: {len(bad)}")
for b in bad[:15]: print("  ",hex(b[0]),b[1][:90],b[2][:50])
