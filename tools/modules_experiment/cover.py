import pickle,collections
E,size,seen,mac,proj,scc=pickle.load(open('/root/w/an.pkl','rb'))
P=set(proj); bysrc=collections.defaultdict(set)
for h in P:
    for s in seen[h]:
        if s[1].startswith('src/'): bysrc[s].add(h)
left=set(P);cover=[]
while left:
    s=max(sorted(bysrc),key=lambda s:(len(bysrc[s]&left)>0,len(bysrc[s]&left)-0.02*len(bysrc[s])));g=bysrc[s]&left
    if not g: break
    cover.append((s,len(g)));left-=g
print(len(cover),'left',len(left),[x.split('/')[-1] for x in left][:20])
pickle.dump(cover,open('/root/w/cover.pkl','wb'))
