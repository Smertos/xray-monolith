# how many files one header edit rebuilds, from the generated tree
import re,os,glob,collections
W='/home/claude/mod/src/'; O=W+'modules/'
hd={};imp={}
for f in glob.glob(O+'*.cppm'):
    s=open(f,encoding='latin-1').read(); m=re.search(r'export module ([\w.]+);',s)[1]
    hd[m]=re.findall(r'#include "([^"]+)"',s.split('export module',1)[1]); imp[m]=set(re.findall(r'^\s*(?:export )?import ([\w.]+);',s,re.M))
src={}
for r,d,fs in os.walk(W):
    if '/3rd party' in r or '/modules' in r: continue
    for f in fs:
        if f.endswith('.cpp'):
            s=open(r+'/'+f,encoding='latin-1').read(); i=re.findall(r'^import ([\w.]+);',s,re.M)
            if i: src[r+'/'+f]=set(i)
rev=collections.defaultdict(set)
for m,i in imp.items():
    for x in i: rev[x].add(m)
def down(m):
    v=set();st=[m]
    while st:
        x=st.pop()
        if x in v: continue
        v.add(x); st+=rev[x]
    return v
rows=[]
for m in hd:
    D=down(m); n=sum(1 for i in src.values() if i&D); dr=sum(1 for i in src.values() if m in i)
    rows+=[(n,dr,len(D),m)]*len(hd[m])
rows.sort(); L=len(rows); q=lambda p:rows[int(L*p)][0]
print('modules',len(hd),'headers',L,'sources rebuilt per header edit: mean %.0f'%(sum(r[0] for r in rows)/L),'quartiles',q(.1),q(.25),q(.5),q(.75),'| direct importers only: mean %.0f median %d'%(sum(r[1] for r in rows)/L,sorted(r[1] for r in rows)[L//2]))
