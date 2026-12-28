# inc.py <kind> <builds...>: makes a real change to one file, rebuilds the game in each build, prints the times
import subprocess,sys,re,time,os
F={'cpp1':'src/xrGame/Inventory.cpp','cpp2':'src/xrGame/ai/monsters/bloodsucker/bloodsucker.cpp','cpp3':'src/xrEngine/device.cpp',
'leaf':'src/xrGame/BreakableObject.h','mid':'src/xrGame/inventory_item.h','central':'src/xrCore/_vector3d.h'}
k=sys.argv[1]; f=F.get(k,k)
def sh(c): return subprocess.run(['docker','exec','xr','bash','-c','. /root/w/env.sh; '+c],capture_output=True,text=True)
n=int(time.time()); NOEDIT=os.environ.get('NOEDIT')
for R in ('/home/claude/xray-monolith/','/home/claude/mod/'):
    if NOEDIT: break
    s=open(R+f,encoding='latin-1',newline='').read()
    open(R+f,'w',encoding='latin-1',newline='').write(s.rstrip('\r\n')+f'\nstruct XrProbe{n};\n' if k!='cpp' else s)
for b in sys.argv[2:]:
    r=sh(f'cd /root/w/b/{b}; [ -z "$(ninja -n xrEngine | grep -v {os.path.basename(f)} | tail -1)" ]; time timeout 300 ninja -j4 xrEngine')
    t=lambda x:(lambda m:int(m[1])*60+float(m[2]))(re.search(x+r'\s+(\d+)m([\d.]+)s',r.stderr))
    w,u=t('real'),t('user')+t('sys'); steps=re.findall(r'\[\d+/(\d+)\]',r.stdout)
    print(f'{k:8} {b:6} wall {w:6.1f} cpu {u:6.1f} busy {u/w:.2f} steps {steps[-1] if steps else 0} {"FAILED" if "FAILED" in r.stdout else ""}',flush=True)
    open('/root/w/inc.log','a').write(f'{k} {b} {w} {u} {steps[-1] if steps else 0} {"FAILED" if "FAILED" in r.stdout else ""}\n')
