# repeated template instantiations of a -ftime-trace build: trace.py <build directory>
import json,sys,collections,subprocess,re
from concurrent.futures import ProcessPoolExecutor as P
def cls(d):
    # the class specialization before the last :: outside <>
    n=0;cut=None
    for i,c in enumerate(d):
        if c=='<': n+=1
        elif c=='>' and d[i-1:i]!='-': n-=1
        elif c==':' and d[i:i+2]=='::' and n==0: cut=i
    return d[:cut] if cut and '<' in d[:cut] else None
def one(p):
    ev=[e for e in json.load(open(p))['traceEvents'] if e['name'] in('InstantiateFunction','InstantiateClass')]
    ev.sort(key=lambda e:(e['ts'],-e['dur'])); st=[];R=collections.Counter()
    ex=[e['dur'] for e in ev]
    for i,e in enumerate(ev):
        while st and ev[st[-1]]['ts']+ev[st[-1]]['dur']<=e['ts']: st.pop()
        if st: ex[st[-1]]-=e['dur']
        st.append(i)
    for e,x in zip(ev,ex):
        d=e['args']['detail']; k=(d if e['name']=='InstantiateClass' else cls(d) or 'fn '+re.sub(r'<.*','',d)); R[k]+=x/1e6
    return R
if __name__=='__main__':
    F=[p for p in subprocess.run(['find',sys.argv[1]+'/src','-name','*.json'],capture_output=True,text=True).stdout.split('\n') if '.dir/' in p and '3rd party' not in p and p.endswith('.json') and 'CXX' not in p.split('/')[-1] and 'modules/' not in p]
    R=collections.Counter();N=collections.Counter()
    with P(4) as ex:
        for r in ex.map(one,F,chunksize=20): R.update(r); N.update(r.keys())
    rep=collections.Counter({k:v*(N[k]-1)/N[k] for k,v in R.items()})
    print('all %.1f s, repeats %.1f s, in %d names'%(sum(R.values()),sum(rep.values()),len(R)))
    L=rep.most_common(); a=0
    for i,(k,v) in enumerate(L):
        a+=v
        if i in(9,29,99,299,999): print(i+1,'names: %.1f s'%a)
    for k,v in L[:60]: print(f'{v:6.2f} {N[k]:5} {k[:170]}')
