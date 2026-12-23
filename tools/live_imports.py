"""live_imports.py <eboot.bin>: the console imports that no live code calls. Follows calls and references from the entry, the
static initialisers and every address the port names; overridden functions are not entered. A table in data counts only once
live code or live data refers to it, objects being delimited by the addresses anybody refers to. FREE: could be retired
(kRetired, native/src/runtime.cpp), with its overridden callers. RETIRED BUT LIVE: a retired one with a caller left."""
import re,sys,glob,struct,collections,bisect,subprocess,os
os.chdir(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); eboot=sys.argv[1]
A='analysis/ps4-0133/'
slot={}
for l in open(A+'imports.tsv'):
    f=l.rstrip('\n').split('\t')
    if f[0].startswith('0'): slot[int(f[0],16)]=(f[3],f[4])
refs=collections.defaultdict(set); stub={}; cur=None; funcs=[]
rx=re.compile(r'0x0*([0-9a-f]{4,8})\b')
for p in sorted(glob.glob(A+'disasm/*.asm')):
    for l in open(p):
        if re.match(r'; [0-9a-f]{8}\b',l): cur=int(l.split()[1],16); funcs.append(cur); continue
        jmp=' JMP ' in ' '+l.replace('\t',' ')
        for m in rx.finditer(l):
            t=int(m[1],16)
            if t in slot and jmp: stub[cur]=slot[t]
            refs[cur].add(t)
fs=set(funcs); order=sorted(funcs)
s=subprocess.run("grep -rhoE 'D1_ENHANCED(_[A-Z]+)?\\([0-9a-f]{8}' enhanced | grep -oE '[0-9a-f]{8}$'",shell=True,capture_output=True,text=True).stdout.split()
over={int(x,16) for x in s}
d=open(eboot,'rb').read()
phoff,=struct.unpack_from('<Q',d,32); n,=struct.unpack_from('<H',d,56)
segs=[]
for i in range(n):
    t,fl,o,v,_,fsz,msz,_=struct.unpack_from('<IIQQQQQQ',d,phoff+56*i)
    if t in(1,0x61000010) and fsz: segs.append((v,o,fsz,fl)); print('seg',hex(v),hex(o),hex(fsz),fl,file=sys.stderr)
data=[x for x in segs if not x[3]&1] 
val={}
for v,o,sz,fl in segs:
    lo=0x012aae00 if fl&1 else v
    for a in range((lo+7)&~7,v+sz-7,8):
        x,=struct.unpack_from('<Q',d,o+a-v)
        if 0x1000<=x<0x3000000: val[a]=x
dyn={}; base=0
for i in range(n):
    t,fl,o,v,_,fsz,msz,_=struct.unpack_from('<IIQQQQQQ',d,phoff+56*i)
    if t==0x61000000: base=o
    if t==2:
        for j in range(0,fsz,16):
            k,x=struct.unpack_from('<QQ',d,o+j); dyn[k]=x
rel=0
for j in range(dyn[0x6100002f],dyn[0x6100002f]+dyn[0x61000031],24):
    a,inf,ad=struct.unpack_from('<QQQ',d,base+j)
    if inf==8: val[a]=ad; rel+=1
print('relocations',rel,{hex(k):hex(v) for k,v in dyn.items() if k<40},file=sys.stderr)
isdata=lambda a:a>=0x012ac400
marks=set()
for f in refs: marks|={t for t in refs[f] if isdata(t)}
marks|={x for x in val.values() if isdata(x)}
marks=sorted(marks); addrs=sorted(val)
seen=set(); dseen=set(); q=[]; why={}
def fadd(f,w):
    if f in fs and f not in seen and f not in over: seen.add(f); why[f]=w; q.append(('f',f))
def dadd(a,w):
    i=bisect.bisect_right(marks,a)-1
    if i>=0 and marks[i] not in dseen: dseen.add(marks[i]); why[marks[i]]=w; q.append(('d',i))
def run():
    while q:
        k,x=q.pop()
        if k=='f':
            for t in refs[x]:
                if t in fs: fadd(t,x)
                elif isdata(t): dadd(t,x)
        else:
            a=marks[x]; e=marks[x+1] if x+1<len(marks) else a+8
            for j in range(bisect.bisect_left(addrs,a),bisect.bisect_left(addrs,e)):
                t=val[addrs[j]]
                if t in fs: fadd(t,a)
                elif isdata(t): dadd(t,a)
# roots: the entry, static initialisers (the init array), everything a reconstructed override calls by address
fadd(0,'entry')
for f in order:
    if f<0x100 : fadd(f,'entry')
txt=subprocess.run("grep -rhoE --exclude=lock_sites.inc '0x0[0-9a-f]{7}' enhanced include native/src",shell=True,capture_output=True,text=True).stdout.split()
rt=open('native/src/runtime.cpp').read(); 
for x in set(txt):
    t=int(x,16)
    if t in fs: fadd(t,'port')
    elif isdata(t): dadd(t,'port')
ia,iz=dyn.get(25),dyn.get(27)
if ia:
    for a in range(ia,ia+iz,8): fadd(val.get(a,0),'init')
for k in (12,13):
    if k in dyn: fadd(dyn[k],'init')

run()
print(len(seen),'live functions of',len(fs),file=sys.stderr)
callers=collections.defaultdict(set); live=collections.defaultdict(set)
rev=collections.defaultdict(set)
for f in refs:
    for t in refs[f]:
        if t in stub: callers[stub[t]].add(f); (live[stub[t]].add(f) if f in seen else 0)
        elif t in slot and f not in stub: callers[slot[t]].add(f); (live[slot[t]].add(f) if f in seen else 0)
        elif t in fs: rev[t].add(f)
# The locks that middleware takes inline: every call of these stubs is made the PC's at load (tools/lock_sites.py --check
# and tests/replay/verify_lock_sites.py hold the table to every one).
for t in set(re.findall(r'\{0x[0-9a-f]+, [01], 0x([0-9a-f]+),',open('native/src/lock_sites.inc').read())):
    callers.pop(stub[int(t,16)],None); live.pop(stub[int(t,16)],None)
# An override that calls an import's stub itself is a caller, too.
for f in subprocess.run("grep -rlE '0x0[0-9a-f]{7}' enhanced native/src | grep -v lock_sites.inc",shell=True,capture_output=True,text=True).stdout.split():
    for x in re.findall(r'0x0[0-9a-f]{7}',re.sub(r'//.*','',open(f).read())):
        if int(x,16) in stub: callers[stub[int(x,16)]].add(f); live[stub[int(x,16)]].add(f)
ret=set((a,b) for a,b in re.findall(r'\{"(lib\w+)", "(\w+)", "P\d+[^"]*"',rt))
if __name__=='__main__':
    for k in sorted(callers):
        if k in ret:
            if live[k]: print('RETIRED BUT LIVE',k,[x if isinstance(x,str) else hex(x) for x in live[k]][:3])
        elif not live[k]: print('FREE',k[0],k[1],' '.join(hex(x) for x in sorted(y for y in callers[k] if not isinstance(y,str)) if x in over),'|',len(callers[k]))
    c=collections.Counter(k[0] for k in callers if k not in ret and live[k]); print('left',dict(c))
