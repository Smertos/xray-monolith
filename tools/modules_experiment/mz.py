#!/usr/bin/env python3
"""Plans the modules from the include graph and rewrites the tree W."""
import pickle,re,collections,sys,os,json,shutil,subprocess
sys.setrecursionlimit(100000)
R='/home/claude/xray-monolith/'; W='/home/claude/mod/'
LIMIT=int(os.environ.get('XR_LIMIT','5000'))
E,size,seen,mac,proj,_=pickle.load(open('/root/w/an.pkl','rb'))
units,part,T,Sg,impl,why,TXT,late=pickle.load(open('/root/w/g3.pkl','rb'))
defs,users,conf,multi=pickle.load(open('/root/w/mac.pkl','rb'))
P=set(proj); U=set(units)
import fixes
read=lambda f:open(R+f,encoding='latin-1',newline='').read()
srcs=collections.defaultdict(set)
for h,l in seen.items():
    for t,f in l: srcs[(t,f)].add(h)
srcfiles=sorted({f for t,f in srcs if f.startswith('src/')})
# --- vendored code inside src/ that stays textual
VENDOR=re.compile(r'(third_party/|/rt_|lzo|PPMd|SubAlloc|Coder\.hpp|atlas_stalker|\.spv\.inc|gamespy|resource\.h$|tri-colliderknoopc|dcTriangle|stdafx_|WinAdapter)',re.I)
# --- third party headers that become modules: name -> entry headers
third=[h for h in seen if '/3rd party/' in h or h.startswith('sdk/')]
def tgroup(h):
    if re.search(r'/(luajit-2|luabind|lua_extensions)/|sdk/include/luabind',h): return 'lua'
    if '/ode/' in h: return 'ode'
    if re.search(r'/(vulkan-headers|volk|vma)',h): return 'vulkan'
    if '/fastdelegate/' in h: return 'fastdelegate'
    if '/imgui' in h: return 'imgui'
    if re.search(r'optick',h,re.I): return 'optick'
    return None
entries=collections.defaultdict(list)
for h in third:
    g=tgroup(h)
    if g and any(h in E.get(a,()) for a in list(P)+srcfiles): entries[g].append(h)
textual={h for h in units if VENDOR.search(h)}|{h for h in units if h in fixes.TEXTUAL}
users_of=collections.Counter({h:len({f for t,f in seen[h]}) for h in units})
textual|={h for h in units if users_of[h]<=1 or (size.get(h,0)==0 and not T.get(h))}
M=[h for h in units if h not in textual]; MS=set(M)
def root(h):
    k=0
    while part.get(h) not in(None,'SRC') and k<9: h=part[h];k+=1
    return h
# dependencies between module headers; a textual header passes its own on
def expand(hs,G):
    out=set();stk=list(hs);vis=set()
    while stk:
        x=stk.pop()
        if x in vis: continue
        vis.add(x)
        if x in MS: out.add(x)
        elif x in U: stk+=list(G.get(x,()))
    return out
inl={}  # header -> its late units
for t in late:
    t=root(t)
    for h in T.get(t,()):
        if t in MS and h in MS and any(t==root(x) for x in E.get(h,())): inl.setdefault(h,set()).add(t)
TD={h:expand(T.get(h,()),T)-{h} for h in M}; SD={h:expand(Sg.get(h,()),Sg)-{h} for h in M}
for a,b in fixes.DEPS:
    if a in SD and b in MS: SD[a].add(b)
for h in M:
    for x in list(TD[h]): TD[h]|=inl.get(x,set())-{h}
    TD[h]-= {t for t in inl.get(h,())}
    SD[h]-= {t for t in inl.get(h,())}
third_of=collections.defaultdict(set)
for h in M:
    fs=[h]+[p for p in part if root(p)==h]
    for f in fs:
        for x in E.get(f,()):
            g=tgroup(x) if x in third else None
            if g: third_of[h].add('third.'+g)
def sccs(G,V):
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
    for v in V:
        if v not in idx: go(v)
    return out
G={h:TD[h]|SD[h] for h in M}
order=sccs(G,sorted(M))   # dependencies first
NOCORE={k for k,v in srcs.items() if 'src/xrCore/xrCore.h' not in v and k[1].startswith('src/')}
PURE={h for h in M if any(s in NOCORE for s in seen[h])}
def key(h): return key0(h)+('.pure' if h in PURE else '')
def key0(h):
    d=h.split('/')
    if h=='src/xrCore/ChooseTypes.H': return 'game.main'
    if h.startswith('src/xrCore/'): return 'core'
    if h.startswith(('src/xrEngine/','src/Include/','src/Layers/xrAPI','src/build_config')): return 'engine'
    if h.startswith('src/Layers/'): return 'r5'
    if h.startswith(('src/xrGame/','src/xrServerEntities/')):
        n=users_of[h]; b='base' if n>600 else 'common' if n>100 else ''
        if b: return 'game.'+b
        sub='.'.join(d[2:-1][:2]) if d[1]=='xrGame' else 'server'
        sub=sub.replace('ai.','').replace('monsters.','monsters.')
        return 'game.'+(sub.lower() or 'main')+('.leaf' if n<=8 else '')
    if h.startswith('src/xrCDB/') and re.search(r'OPC_|Opcode',h): return 'opcode'
    return d[1].lower().replace('xr','',1)
KL=lambda k:10**9 if k=='core' else LIMIT
cl={};C={}   # header->cluster ; cluster->{key,lines,deps,items}
def reaches(a,b):
    st=[a];v=set()
    while st:
        x=st.pop()
        if x==b: return True
        if x in v: continue
        v.add(x); st+=C[x]['deps']
    return False
num=collections.Counter(); LAM=float(os.environ.get('XR_LAM','0'))
def byuse():
    # joins headers that the same sources use: the price of a join is the sources that an edit would rebuild for nothing
    D=pickle.load(open('/root/w/direct.pkl','rb')); sid={f:i for i,f in enumerate(sorted(D))}; R=collections.defaultdict(int)
    for f,t in D.items():
        for h in t: R[h]|=1<<sid[f]
    cnt=lambda x:x.bit_count()
    for grp in reversed(order):
        u=0
        for h in grp: u|=R[h]
        for h in grp:
            for d in G[h]: R[d]|=u
        for h in grp: R[h]|=u
    print('ideal: mean sources per header edit %.0f'%(sum(cnt(R[h]) for h in M)/len(M)))
    for grp in order:
        k0=['core' if key(h)=='core' else 'pure' if h in PURE else 'opcode' if key(h)=='opcode' else 'x' for h in grp]; k='core' if 'core' in k0 else k0[0]
        dep={cl[d] for h in grp for d in G[h] if d in cl}; n=sum(size.get(h,0) for h in grp); r=0
        for h in grp: r|=R[h]
        best=None
        for c in C:
            q=C[c]
            if q['kind']!=k: continue
            if k!='core':
                if q['lines']+n>LIMIT: continue
                j=q['R']|r; p=q['n']*cnt(j&~q['R'])+len(grp)*cnt(j&~r)
                for d in dep-q['deps']-{c}: p+=C[d]['n']*cnt(q['R']&~C[d]['R'])
                if k!='opcode' and p>LAM or best and p>=best[0]: continue
                if any(d!=c and reaches(d,c) for d in dep): continue
            else: p=0
            best=(p,c)
        if best: c=best[1]
        else:
            nm=key(grp[0]); num[nm]+=1; c=nm+(str(num[nm]) if num[nm]>1 else ''); C[c]={'key':nm,'kind':k,'lines':0,'deps':set(),'items':[],'R':0,'n':0}
        for h in grp: cl[h]=c
        q=C[c]; q['items'].append(grp); q['lines']+=n; q['deps']|=dep-{c}; q['R']|=r; q['n']+=len(grp)
        st=list(dep)
        while st: # everything below is now needed by the users of this module
            d=st.pop()
            if d!=c and r&~C[d]['R']: C[d]['R']|=r; st+=C[d]['deps']
if LAM: byuse()
else:
  for grp in order:
      grp=[h for h in grp]
      k=collections.Counter(key(h) for h in grp).most_common(1)[0][0]
      if len(grp)>1 and any(key(h)=='core' for h in grp): k='core'
      dep={cl[d] for h in grp for d in G[h] if d in cl}
      n=sum(size.get(h,0) for h in grp); best=None
      for c in reversed([c for c in C if C[c]['key']==k]):
          if C[c]['lines']+n>KL(k): continue
          if any(d!=c and reaches(d,c) for d in dep): continue
          sc=len(dep&(C[c]['deps']|{c}))-len(dep-C[c]['deps']-{c})*0.5
          if best is None or sc>best[0]: best=(sc,c)
      if best: c=best[1]
      else:
          num[k]+=1; c=k+(str(num[k]) if num[k]>1 else ''); C[c]={'key':k,'lines':0,'deps':set(),'items':[]}
      for h in grp: cl[h]=c
      C[c]['items'].append(grp); C[c]['lines']+=n; C[c]['deps']|=dep-{c}

# order within a cluster: that of the source that includes the most of it
TU=pickle.load(open('/root/w/order.pkl','rb')); TUS={k:set(v) for k,v in TU.items()}
guarded=lambda h:'#pragma once' in read(h) or bool(re.search(r'#\s*ifndef\s+(\w+)\s+#\s*define\s+\1\b',TXT[h]))
def emit(c):
    items={h for g in C[c]['items'] for h in g}; done=[]
    items-={h for h in items if h in late and not guarded(h) and T.get(h,set())&items}
    for h in [x for x in fixes.ORDER.get(c,[]) if x in items]: done.append(h); items.discard(h)
    while items:
        cand={s for h in items for s in seen[h] if s in TUS}
        s=max(sorted(cand),key=lambda s:(len(TUS[s]&items),-len(TU[s])))
        if not TUS[s]&items: done+=sorted(items); break
        for h in TU[s]:
            if h in items: done.append(h); items.discard(h)
    return done
def depth():
    m={}
    def f(c):
        if c not in m: m[c]=(C[c]['lines']+300)+max([f(d) for d in C[c]['deps']],default=0)
        return m[c]
    k={}
    def g(c):
        if c not in k: k[c]=1+max([g(d) for d in C[c]['deps']],default=0)
        return k[c]
    return max(map(f,C)),max(map(g,C))
if __name__=='__main__':
    print([(a[4:],b[4:],'T' if b in TD[a] else 'S') for a in M if key(a)=='core' for b in G[a] if key(b)!='core'])
    print('module headers',len(M),'lines',sum(size.get(h,0) for h in M),'textual',len(textual),'clusters',len(C),'critical lines, depth',depth())
    for c in C: print(f"{c:28}{len(sum(C[c]['items'],[])):5}{C[c]['lines']:7} deps {len(C[c]['deps'])}")
    print({g:[x.split('/')[-1] for x in v] for g,v in entries.items()})
