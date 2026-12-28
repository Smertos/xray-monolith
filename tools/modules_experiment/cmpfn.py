# compares the machine code of each function in two executables, addresses and offsets removed
import subprocess,re,sys,collections,hashlib
def load(p):
    r=subprocess.Popen(['/opt/llvm/bin/llvm-objdump','-d','--no-show-raw-insn','--no-leading-addr',p],stdout=subprocess.PIPE,text=True,errors='replace')
    F={};cur=None;h=[]
    for l in r.stdout:
        m=re.match(r'^(?:[0-9a-f]+ )?<(.+)>:$',l)
        if m:
            if cur: F.setdefault(cur,[]).append(h)
            cur=m[1];h=[];continue
        l=l.strip()
        if cur and l:
            if re.match(r'(nop|int3|xchgw?\s+%ax, %ax|data16|cs)',l): continue
            t=re.search(r'<([^>+]+)(\+0x[0-9a-f]+)?>',l)
            tgt=(t[1] if t and t[1]!=cur else 'self') if t else ''
            l=re.sub(r'\s*#.*','',l); l=re.sub(r'-?0x[0-9a-f]+\(%rip\)','RIP',l); l=re.sub(r'(j\w+|call\w*)\s+0x[0-9a-f]+.*',r'\1 ',l)+tgt if re.match(r'(j\w+|call)',l) else re.sub(r'<.*?>','',l)
            h.append(re.sub(r'\s+',' ',l))
    if cur: F.setdefault(cur,[]).append(h)
    return F
a,b=load(sys.argv[1]),load(sys.argv[2])
print('functions',len(a),len(b),'only a',len(set(a)-set(b)),'only b',len(set(b)-set(a)))
same=diff=0;D=[]
for k in set(a)&set(b):
    if sorted(map(tuple,a[k]))==sorted(map(tuple,b[k])): same+=1
    else: diff+=1; D.append((abs(sum(map(len,a[k]))-sum(map(len,b[k]))),sum(map(len,a[k])),sum(map(len,b[k])),k))
print('same',same,'different',diff); D.sort(reverse=True)
import pickle; pickle.dump(([x for x in D],sorted(set(a)-set(b)),sorted(set(b)-set(a))),open('/root/w/cmp.pkl','wb'))
for x in D[:25]: print(x[1],x[2],subprocess.run(['c++filt',x[3]],capture_output=True,text=True).stdout.strip()[:140])
ia=sum(len(h) for v in a.values() for h in v); ib=sum(len(h) for v in b.values() for h in v); print('instructions',ia,ib,'%.2f%%'%(100*(ib-ia)/ia))
c=collections.Counter(); W=[]
for _,x,y,k in D:
    A=[i for v in a[k] for i in v]; B=[i for v in b[k] for i in v]
    ha=collections.Counter(i.split(' ')[0] for i in A); hb=collections.Counter(i.split(' ')[0] for i in B)
    callsA=sorted(i for i in A if i.startswith('call')); callsB=sorted(i for i in B if i.startswith('call'))
    kind='same instructions, other registers or order' if ha==hb else 'other calls (inlining)' if callsA!=callsB else 'other instructions'
    c[kind]+=1
    fp=lambda h:{i:n for i,n in h.items() if i.startswith(('cvtss2sd','cvtsd2ss','mulsd','divsd','addsd'))}
    if fp(ha)!=fp(hb): W.append((k,fp(ha),fp(hb),kind))
    if kind=='other instructions': W.append((k,'-',(ha-hb),(hb-ha)))
print(c); 
for w in W[:25]: print(subprocess.run(['c++filt',w[0]],capture_output=True,text=True).stdout.strip()[:100],w[1:])
