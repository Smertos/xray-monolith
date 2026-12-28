# top-level declarations per header: which ones cannot stand in an export block
import sys; sys.path.insert(0,'/root/w'); 
from refs import *
def run2(a):
    s,mine=a; mine=set(mine); e=cc[s]
    args=shlex.split(e['command'])[1:]; out=[];i=0
    while i<len(args):
        x=args[i]
        if x=='-Xclang': i+=2; continue
        if x in('-o','-MF','-MT'): i+=2; continue
        if x in('-MD','-c','-Winvalid-pch') or x.endswith('.cpp'): i+=1; continue
        out.append(x); i+=1
    pch=re.search(r'-Xclang -include -Xclang (\S+cmake_pch\.hxx)',e['command'])
    if pch: out+=['-include',pch.group(1)]
    out+=['-resource-dir','/opt/llvm/lib/clang/23','-w']; os.chdir(e['directory'])
    tu=C.Index.create().parse(R+s[1],args=out,options=0); res=[]
    def top(c,ns):
        for x in c.get_children():
            f=x.location.file
            if x.kind==K.LINKAGE_SPEC or x.kind==K.UNEXPOSED_DECL: top(x,ns); continue
            if x.kind==K.NAMESPACE: top(x,ns+[x.spelling]); continue
            h=S(f.name) if f else None
            if h not in mine: continue
            sp=x.semantic_parent
            ool=sp is not None and sp.kind in(K.CLASS_DECL,K.STRUCT_DECL,K.CLASS_TEMPLATE,K.UNION_DECL,K.CLASS_TEMPLATE_PARTIAL_SPECIALIZATION)
            res.append((h,'/'.join(ns),x.kind.name,x.spelling,ool,x.extent.start.offset,x.extent.end.offset,x.extent.start.file.name==f.name if x.extent.start.file else False,x.linkage.name))
    top(tu.cursor,[]); return res
if __name__=='__main__':
    cover=pickle.load(open('/root/w/cover.pkl','rb')); E,size,seen,mac,proj,scc=pickle.load(open('/root/w/an.pkl','rb'))
    left=set(proj)|{h for h in seen if '/3rd party/' in h}; jobs=[]
    for s,n in cover:
        m={h for h in left if s in seen[h]}; left-=m; jobs.append((s,sorted(m)))
    with Pool(4) as p: r=sum(p.map(run2,jobs,chunksize=1),[])
    pickle.dump(r,open('/root/w/ool.pkl','wb'))
    g3=pickle.load(open('/root/w/g3.pkl','rb')); late=g3[-1]; part=g3[1]
    o=[x for x in r if x[4]]
    f=collections.defaultdict(lambda:[0,0,0])
    for x in r:
        f[x[0]][0 if not x[4] else 2 if x[1] else 1]+=1
    print('decls',len(r),'ool',len(o),'files with ool',sum(1 for v in f.values() if v[1]+v[2]))
    mixed=[(k,v) for k,v in f.items() if v[0] and (v[1] or v[2])]
    print('only ool',sum(1 for v in f.values() if not v[0]),'mixed',len(mixed),'mixed with ns ool',len([1 for k,v in mixed if v[2]]))
    print([ (k.split('/')[-1],v) for k,v in mixed if v[2]][:60])
    print('internal linkage',[(x[0].split('/')[-1],x[3],x[2]) for x in r if x[8]=='INTERNAL'][:150])
