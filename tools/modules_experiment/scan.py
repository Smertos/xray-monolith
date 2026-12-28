# For every project source: include directives and macros per file, from "clang -E -dI -dD" without a PCH.
import json,re,sys,subprocess,os,collections,pickle
from concurrent.futures import ThreadPoolExecutor
R='/home/claude/xray-monolith/'
cc=json.load(open('/root/w/b/base-clang/compile_commands.json'))
skip=('/ode/','/luabind/','/imgui','/crypto','/optick','CxImage','cximage','luajit','/lua_ext')
jobs={}
for e in cc:
    if not e['file'].endswith('.cpp') or '/3rd party/' in e['file']: continue
    t=re.search(r'CMakeFiles/([^/]+)\.dir',e['output']).group(1)
    jobs[(t,e['file'])]=e
mark=re.compile(r'^# (\d+) "([^"]*)"(.*)$'); inc=re.compile(r'^\s*#\s*include\s+(["<])([^">]+)[">]\s*/\* clang'); dfn=re.compile(r'^#define (\w+)(.*)$'); und=re.compile(r'^#undef (\w+)')
def norm(p,d): return os.path.normpath(p if p.startswith('/') else d+'/'+p)
def one(k):
    e=jobs[k]; c=e['command']
    c=re.sub(r'-Xclang -include-pch.*?-include \S+','',c); c=re.sub(r'-Xclang -include-pch -Xclang (".*?"|\S+)','',c)
    pre=re.search(r'-Xclang -include -Xclang ("[^"]*"|\S+cmake_pch\S*)',e['command'])
    c=re.sub(r' -o \S+','',c); c=re.sub(r' -MD.*? -MF \S+','',c); c=re.sub(r' -c ',' -E -dI -dD -w ',c)
    p=subprocess.run(['bash','-c','cd '+e['directory']+'; '+c],capture_output=True,text=True,errors='replace')
    cur=None;edges=collections.OrderedDict();macros={};lines=collections.Counter();pend=None;stack=[]
    for l in p.stdout.splitlines():
        if l.startswith('# '):
            m=mark.match(l)
            if m:
                f=m.group(2); 
                if not f.startswith('<'): f=norm(f,e['directory'])
                if pend and ' 1' in m.group(3): edges[(pend[0],f)]=pend[1]; pend=None
                cur=f; continue
        m=inc.match(l)
        if m: 
            if pend: edges[(pend[0],'?'+pend[1])]=pend[1]
            pend=(cur,m.group(1)+m.group(2)); continue
        m=dfn.match(l)
        if m:
            if cur and cur[0]!='<': macros.setdefault(cur,{})[m.group(1)]=m.group(2)
            continue
        if l.strip(): lines[cur]+=1
    if pend: edges[(pend[0],'?'+pend[1])]=pend[1]
    return k,edges,macros,lines,p.returncode,p.stderr[-300:]
if __name__=='__main__':
    with ThreadPoolExecutor(4) as ex: r=list(ex.map(one,jobs))
    pickle.dump(r,open('/root/w/scan.pkl','wb'))
    print(len(r),'bad',sum(1 for x in r if x[4])); 
    for x in [x for x in r if x[4]][:5]: print(x[0],x[5])
