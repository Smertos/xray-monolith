import pickle,collections,re,sys
sys.setrecursionlimit(100000)
R='/home/claude/xray-monolith/'
r=pickle.load(open('/root/w/scan.pkl','rb'))
E=collections.defaultdict(set); size={}; seen=collections.defaultdict(set); macros=collections.defaultdict(dict)
S=lambda p:p[len(R):] if p.startswith(R) else 'src/3rd party/vulkan-headers/include/'+p[len('/opt/xc/include/'):] if p.startswith(('/opt/xc/include/vulkan/','/opt/xc/include/vk_video/')) else p
for (t,f),edges,mac,lines,rc,_ in r:
    for (a,b),d in edges.items():
        if a and not b.startswith('?'): E[S(a)].add(S(b))
    for a,m in mac.items(): macros[S(a)].update(m)
    for a in list(mac)+[b for a_,b in edges if not b.startswith('?')]:
        if a and a[0]=='/': seen[S(a)].add((t,S(f))); size.setdefault(S(a),0)
    for a,n in lines.items():
        if a: a=S(a); size[a]=max(size.get(a,0),n); seen[a].add((t,S(f)))
hdr=[h for h in seen if h.startswith('src/') and not h.endswith(('.cpp','.c'))]
proj=[h for h in hdr if '/3rd party/' not in h]
print('project headers used',len(proj),'lines',sum(size[h] for h in proj),'3rd',len(hdr)-len(proj))
# unresolved '?' = already included: resolve by name
base=collections.defaultdict(list)
for h in seen: base[h.split('/')[-1].lower()].append(h)
amb=0
for (t,f),edges,_,_,_,_ in r:
    for (a,b),d in edges.items():
        if a and b.startswith('?'):
            n=d.strip('"<>').replace('\\','/'); c=base.get(n.split('/')[-1].lower(),[])
            tail='/'.join(x for x in n.split('/') if x not in('..','.')).lower()
            c2=[x for x in c if x.lower().endswith('/'+tail)] or c
            if len(c2)>1:
                d0=S(a).rsplit('/',1)[0]; c3=[x for x in c2 if x.rsplit('/',1)[0]==d0]; c2=c3 or c2; amb+=len(c2)>1
            if c2: E[S(a)].add(c2[0])
print('ambiguous',amb)
P=set(proj)
# SCC
idx={};low={};st=[];on=set();scc=[];cnt=[0]
def go(v):
    idx[v]=low[v]=cnt[0];cnt[0]+=1;st.append(v);on.add(v)
    for w in E[v]:
        if w not in P: continue
        if w not in idx: go(w);low[v]=min(low[v],low[w])
        elif w in on: low[v]=min(low[v],idx[w])
    if low[v]==idx[v]:
        c=[]
        while 1:
            w=st.pop();on.discard(w);c.append(w)
            if w==v:break
        scc.append(c)
for h in proj:
    if h not in idx: go(h)
print('sccs',len(scc),'cycles',[len(c) for c in sorted(scc,key=len,reverse=True)[:12]])
for c in sorted(scc,key=len,reverse=True)[:8]: print(len(c),[x.split('/')[-1] for x in c][:14])
use=collections.Counter({h:len([1 for t,f in seen[h]]) for h in proj})
cum=collections.Counter()
for h in proj:
    n=use[h]; cum['1' if n==1 else '2-5' if n<=5 else '6-50' if n<=50 else '51-300' if n<=300 else '301-1200' if n<=1200 else '>1200']+=1
print('used by n sources:',cum)
g=[(t,f) for (t,f),*_ in r if t=='xrGame']
Hs={}
for (t,f),edges,mac,lines,rc,_ in r:
    if t=='xrGame': Hs[S(f)]={S(a) for a in lines if a and S(a) in P}
import statistics
print('headers per xrGame source: median',statistics.median(len(x) for x in Hs.values()),'max',max(len(x) for x in Hs.values()))
pickle.dump((dict(E),size,{k:set(v) for k,v in seen.items()},dict(macros),proj,scc),open('/root/w/an.pkl','wb'))
