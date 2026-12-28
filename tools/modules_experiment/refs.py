import sys,json,re,pickle,os,collections,shlex
sys.path.insert(0,'/opt/pyclang'); sys.setrecursionlimit(20000)
from clang import cindex as C
C.Config.set_library_file('/opt/llvm/lib/libclang.so')
from multiprocessing import Pool
R='/home/claude/xray-monolith/'
K=C.CursorKind
S=lambda p: os.path.normpath(p)[len(R):] if os.path.normpath(p).startswith(R) else p
cc={}
for e in json.load(open('/root/w/b/base-clang/compile_commands.json')):
    m=re.search(r'CMakeFiles/([^/]+)\.dir',e['output'])
    cc[(m.group(1),S(e['file']))]=e
def run(a):
    s,mine=a; mine=set(mine); e=cc[s]
    args=shlex.split(e['command'])[1:]; out=[];i=0
    while i<len(args):
        x=args[i]
        if x=='-Xclang':
            i+=2; continue
        if x in('-o','-MF','-MT'): i+=2; continue
        if x in('-MD','-c','-Winvalid-pch') or x.endswith('.cpp'): i+=1; continue
        out.append(x); i+=1
    pch=re.search(r'-Xclang -include -Xclang (\S+cmake_pch\.hxx)',e['command'])
    if pch: out+=['-include',pch.group(1)]
    out+=['-resource-dir','/opt/llvm/lib/clang/23','-w']
    os.chdir(e['directory'])
    tu=C.Index.create().parse(R+s[1],args=out,options=0)
    err=[d for d in tu.diagnostics if d.severity>=3]
    edges=collections.defaultdict(set); cache={}
    def fil(c):
        f=c.location.file
        if not f: return None
        n=f.name
        if n not in cache: cache[n]=S(n)
        return cache[n]
    def add(h,c,full):
        if c is None: return
        d=c.get_definition() if c.kind in(K.CLASS_DECL,K.STRUCT_DECL,K.ENUM_DECL,K.CLASS_TEMPLATE) else c
        t=fil(d or c)
        if t and t!=h and t.startswith('src/') : edges[(h,t)].add((c.spelling,full))
    def walk(c,h):
        for x in c.get_children():
            k=x.kind
            if k==K.CXX_BASE_SPECIFIER: add(h,x.type.get_declaration(),True)
            elif k in(K.TYPE_REF,K.TEMPLATE_REF,K.NAMESPACE_REF): 
                if k!=K.NAMESPACE_REF: add(h,x.referenced,False)
            elif k in(K.MEMBER_REF_EXPR,K.DECL_REF_EXPR,K.MEMBER_REF,K.OVERLOADED_DECL_REF): add(h,x.referenced,True)
            elif k in(K.FIELD_DECL,K.VAR_DECL):
                t=x.type.get_canonical()
                while t.kind==C.TypeKind.CONSTANTARRAY: t=t.element_type
                if t.kind==C.TypeKind.RECORD: add(h,t.get_declaration(),True)
                a=x.type
                if a.kind in(C.TypeKind.TYPEDEF,): add(h,a.get_declaration(),False)
            walk(x,h)
    def top(c):
        for x in c.get_children():
            h=fil(x)
            if x.kind in(K.NAMESPACE,K.LINKAGE_SPEC) : top(x); continue
            if h in mine:
                if x.kind in(K.CLASS_DECL,K.STRUCT_DECL): 
                    pass
                walk(x,h)
    top(tu.cursor)
    return s,dict(edges),[str(d) for d in err[:3]]
if __name__=='__main__':
    cover=pickle.load(open('/root/w/cover.pkl','rb')); E,size,seen,mac,proj,scc=pickle.load(open('/root/w/an.pkl','rb'))
    left=set(proj); jobs=[]
    for s,n in cover:
        m={h for h in left if s in seen[h]}; left-=m; jobs.append((s,sorted(m)))
    # split the large ones
    js=[]
    for s,m in jobs:
        for i in range(0,len(m),200): js.append((s,m[i:i+200]))
    with Pool(4) as p: r=p.map(run,js,chunksize=1)
    pickle.dump(r,open('/root/w/refs.pkl','wb'))
    for s,e,err in r:
        if err: print(s,err)
    print(sum(len(e) for _,e,_ in r))
