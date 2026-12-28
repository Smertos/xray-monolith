# compares the value of every macro a source file names, PCH build against module build
import json,subprocess,re,sys,collections,shlex,os
from concurrent.futures import ThreadPoolExecutor as TP
R1,R2='/home/claude/xray-monolith/','/home/claude/mod/'
def load(b,R):
    o={}
    for e in json.load(open(f'/root/w/b/{b}/compile_commands.json')):
        if e['file'].startswith(R+'src/'): o.setdefault(e['file'][len(R):],e)
    return o
A,B=load(sys.argv[1],R1),load(sys.argv[2],R2)
K=[f for f in B if f in A and 'XR_MODULES' in B[f]['command']]
def macros(e,build):
    c=shlex.split(e['command']); o=[];i=0
    while i<len(c):
        if c[i] in('-o','-c'): i+=1 if c[i]=='-c' else 2; continue
        if c[i].startswith('@') : i+=1; continue
        o.append(c[i]); i+=1
    # a PCH replaced by the text of its header
    r=subprocess.run(o+['-E','-dD','-w'],cwd=e['directory'],capture_output=True)
    return r
def tab(e):
    r=macros(e,0); D={}; t=r.stdout.decode('latin-1')
    for m in re.finditer(r'^#(define|undef) (\w+)(.*)$',t,re.M):
        if m[1]=='define': D[m[2]]=re.sub(r'\s+',' ',m[3].strip())
        else: D.pop(m[2],None)
    return D,r.returncode,r.stderr[-200:]
def one(f):
    a,ra,ea=tab(A[f]); b,rb,eb=tab(B[f])
    s=open(R1+f,encoding='latin-1').read(); s=re.sub(r'/\*.*?\*/|//[^\n]*','',s,flags=re.S)
    T=set(re.findall(r'\b[A-Za-z_]\w*',s))
    # and the macros used by those macros
    q=list(T)
    while q:
        w=q.pop()
        for x in re.findall(r'\b[A-Za-z_]\w*',a.get(w,'')+' '+b.get(w,'')):
            if x not in T: T.add(x); q.append(x)
    return f,ra,rb,ea,eb,{w:(a.get(w),b.get(w)) for w in T if a.get(w)!=b.get(w)}
if __name__=='__main__':
    if len(sys.argv)>3: K=[k for k in K if re.search(sys.argv[3],k)]
    M=collections.defaultdict(list); bad=[]
    with TP(6) as p:
        for f,ra,rb,ea,eb,d in p.map(one,K):
            if ra or rb: bad.append((f,ra,rb,ea,eb))
            for w,v in d.items(): M[w,v].append(f)
    print(len(K),'sources; failed',len(bad),bad[:2])
    for (w,v),fs in sorted(M.items(),key=lambda x:-len(x[1])): print(w,'|',str(v[0])[:70],'|',str(v[1])[:70],'|',len(fs),fs[0].split('/')[-1])
