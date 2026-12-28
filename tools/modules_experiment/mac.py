import pickle,re,collections
R='/home/claude/xray-monolith/'
E,size,seen,mac,proj,scc=pickle.load(open('/root/w/an.pkl','rb'))
units,part,T,Sg,impl,why,TXT=pickle.load(open('/root/w/g2.pkl','rb'))
strip=lambda s:re.sub(r'/\*.*?\*/|//[^\n]*','',s,flags=re.S)
third=[h for h in seen if '/3rd party/' in h or h.startswith('sdk/')]
P=set(proj)|set(third)|{f for f in mac if f.startswith(('src/','sdk/')) and not f.endswith(('.cpp','.c'))}
raw={h:open(R+h,encoding='latin-1').read() for h in P}
und={}
for h in P:
    last={}
    for m in re.finditer(r'#\s*(undef|define)\s+(\w+)',raw[h]): last[m[2]]=m[1]
    und[h]={k for k,v in last.items() if v=='undef'}
allund=set().union(*[und[h] for h in P])
defs=collections.defaultdict(dict)
for f in P:
    for k,v in mac.get(f,{}).items():
        if k in und[f]: continue
        g=k.endswith(('_H','_H_','_h','_h_','H__','_included','_INCLUDED','_HPP')) and not v.strip()
        if g: continue
        defs[k][f]=v
srcs=collections.defaultdict(set) # source -> files seen
for h,l in seen.items():
    for t,f in l: srcs[f].add(h)
toks={}
def tk(f):
    if f not in toks:
        toks[f]=set(re.findall(r'\b[A-Za-z_]\w*',strip(open(f if f[0]=='/' else R+f,encoding='latin-1').read())))
    return toks[f]
users=collections.defaultdict(set)
for f in list(proj)+list(srcs):
    for w in tk(f):
        if w in defs and f not in defs[w]: users[w].add(f)
print('candidates',len(users))
conf={}
for k,us in users.items():
    bad=[f for f in us if (f in srcs and not (srcs[f]&set(defs[k])))]
    # headers: seen in some TU without a definer
    for h in us:
        if h in P:
            tus=[s for s in seen[h]]
            if any(not(srcs[f]&set(defs[k])) for t,f in tus): bad.append(h)
    if bad: conf[k]=bad
multi={k:v for k,v in defs.items() if k in users and len({re.sub(r'\s+',' ',x.strip()) for x in v.values()})>1}
print('conflict',len(conf)); 
for k,b in sorted(conf.items(),key=lambda x:-len(x[1])): print('  ',k,[f.split('/')[-1] for f in defs[k]][:3],len(b),'/',len(users[k]),[x.split('/')[-1] for x in b[:4]])
print('multi',len(multi)); 
for k,v in multi.items(): print('  ',k,{f.split('/')[-1]:x.strip()[:50] for f,x in v.items()})
pickle.dump((dict(defs),dict(users),conf,multi),open('/root/w/mac.pkl','wb'))
