import pickle,re,collections,sys
sys.setrecursionlimit(100000)
R='/home/claude/xray-monolith/'
E,size,seen,mac,proj,scc=pickle.load(open('/root/w/an.pkl','rb'))
refs=pickle.load(open('/root/w/refs.pkl','rb'))
P=set(proj)
strip=lambda s:re.sub(r'/\*.*?\*/|//[^\n]*','',s,flags=re.S)
TXT={h:strip(open(R+h,encoding='latin-1').read()) for h in proj}
text={h:{t for t in E.get(h,()) if t in P and t!=h} for h in proj}
for t in ('src/xrGame/cmake_pch.hxx',): pass
fw=lambda h,n:re.search(r'\b(class|struct|enum|enum class)\s+(\w+_API\s+)?'+re.escape(n)+r'\s*(:\s*\w+\s*)?;',TXT[h])
sem=collections.defaultdict(lambda:collections.defaultdict(set))
for s,edges,_ in refs:
    for (h,t),ns in edges.items():
        if h not in P or t not in P: continue
        for n,full in ns:
            if full or not fw(h,n): sem[h][t].add((n,full))
# parts
VEND=re.compile(r'(third_party/|/rt_|lzo|PPMd|SubAlloc|Coder\.hpp|atlas_stalker|\.spv\.inc|gamespy)',re.I)
isguard=lambda h:'#pragma once' in open(R+h,encoding='latin-1').read() or re.search(r'#\s*ifndef\s+(\w+)\s+#\s*define\s+\1\b',TXT[h])
part={}
inc_by=collections.defaultdict(set)
for h in proj:
    for t in text[h]: inc_by[t].add(h)
for t in proj:
    n=t.split('/')[-1].lower()
    pat=re.search(r'(\.inl|\.inc|\.ch|_inline\w*\.h|inline\.h|_impl\w*\.h|_inl\.h|\.ipp)$',n)
    hosts=inc_by[t]
    back=[h for h in hosts if h in sem[t] and t not in E.get(t,())]
    if pat or not isguard(t):
        if len(hosts)==1: part[t]=next(iter(hosts))
        elif hosts: part[t]=None
        elif not isguard(t) or VEND.search(t): part[t]='SRC'
late=set()
import os
for t in list(part):
    h=part[t]
    if h in (None,'SRC') :
        if h is None: del part[t]
        continue
    m=list(re.finditer(r'#\s*include\s+"([^"]+)"',TXT[h])); pos=[x for x in m if x.group(1).replace('\\','/').split('/')[-1].lower()==t.split('/')[-1].lower()]
    if not pos: continue
    rest=TXT[h][pos[-1].end():]; rest='\n'.join(l for l in rest.split('\n') if not l.strip().startswith('#')).strip()
    if rest=='' : late.add(t); del part[t]
print('late units',len(late),'still parts',[(k.split('/')[-1],(v or '').split('/')[-1]) for k,v in part.items() if v!='SRC'])
print('parts',len(part),collections.Counter('one host' if v and v!='SRC' else v for v in part.values()))
print('multi',[ (t.split('/')[-1],[h.split('/')[-1] for h in inc_by[t]]) for t,v in part.items() if v is None][:40])
def root(h):
    k=0
    while part.get(h) not in(None,'SRC') and k<9: h=part[h];k+=1
    return h
units=[h for h in proj if h not in part]
U=set(units)
T=collections.defaultdict(set);Sg=collections.defaultdict(set);why={}
for t in late:
    for h in inc_by[t]: text[h].discard(t); text[t].add(h)
for h in proj:
    a=root(h)
    for t in text[h]:
        b=root(t)
        if a!=b and a in U and b in U: T[a].add(b)
    for t,ns in sem[h].items():
        if t in late and h in inc_by[t]: continue
        b=root(t)
        if a!=b and a in U and b in U: Sg[a].add(b); why.setdefault((a,b),set()).update((h.split('/')[-1],)+x for x in ns)
def clos(G):
    memo={}
    def f(v,st):
        if v in memo: return memo[v]
        s={v}; stk=[v]
        while stk:
            x=stk.pop()
            for y in G[x]:
                if y not in s: s.add(y);stk.append(y)
        memo[v]=s;return s
    return {u:f(u,None) for u in units}
CT=clos(T)
impl={(a,b) for a in units for b in Sg[a] if b not in CT[a]}
print('units',len(units),'text edges',sum(map(len,T.values())),'semantic',sum(map(len,Sg.values())),'implicit',len(impl))
def sccs(G):
    idx={};low={};st=[];on=set();out=[];c=[0]
    def go(v):
        idx[v]=low[v]=c[0];c[0]+=1;st.append(v);on.add(v)
        for w in sorted(G[v]):
            if w not in idx: go(w);low[v]=min(low[v],low[w])
            elif w in on: low[v]=min(low[v],idx[w])
        if low[v]==idx[v]:
            q=[]
            while 1:
                w=st.pop();on.discard(w);q.append(w)
                if w==v:break
            out.append(q)
    for v in units:
        if v not in idx: go(v)
    return out
for name,G in (('text',T),('semantic',Sg),('union',{u:T[u]|Sg[u] for u in units})):
    s=sccs(G); big=sorted((c for c in s if len(c)>1),key=len,reverse=True)
    print(name,'cycles',len(big),[len(c) for c in big[:10]])
    for c in big[:8]:
        if len(c)<40: print('   ',[x.split('/')[-1] for x in c])
pickle.dump((units,part,dict(T),dict(Sg),impl,why,TXT,late),open('/root/w/g3.pkl','wb'))
cnt=collections.Counter(b for a,b in impl); print(cnt.most_common(25))
