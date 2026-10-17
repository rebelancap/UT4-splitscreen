import struct, sys, bisect
def load(path):
    d=open(path,'rb').read()
    pe=struct.unpack_from('<I',d,0x3c)[0]
    nsec=struct.unpack_from('<H',d,pe+6)[0]; optsz=struct.unpack_from('<H',d,pe+20)[0]
    opt=pe+24; base=struct.unpack_from('<Q',d,opt+24)[0]
    dd=opt+112
    secs=[]
    for i in range(nsec):
        s=pe+24+optsz+i*40
        name=d[s:s+8].rstrip(b'\0').decode(); vs,va,rs,ra=struct.unpack_from('<IIII',d,s+8)
        secs.append((name,va,max(vs,rs),ra))
    def off(rva):
        for n,va,sz,ra in secs:
            if va<=rva<va+sz: return rva-va+ra
        raise ValueError(hex(rva))
    def cstr(rva):
        o=off(rva); e=d.index(b'\0',o); return d[o:e].decode('latin1')
    return d,base,dd,off,cstr,secs
def exports(path):
    d,base,dd,off,cstr,_=load(path)
    erva,esz=struct.unpack_from('<II',d,dd)
    if not erva: return []
    e=off(erva)
    nf,nn,af,anp,ao=struct.unpack_from('<IIIII',d,e+20)
    funcs=[struct.unpack_from('<I',d,off(af)+4*i)[0] for i in range(nf)]
    out=[]
    for i in range(nn):
        nr=struct.unpack_from('<I',d,off(anp)+4*i)[0]; o=struct.unpack_from('<H',d,off(ao)+2*i)[0]
        out.append((base+funcs[o],cstr(nr)))
    return out
def imports(path):
    d,base,dd,off,cstr,_=load(path)
    irva,_=struct.unpack_from('<II',d,dd+8)
    res={}
    p=off(irva)
    while True:
        oft,ts,fc,nm,ft=struct.unpack_from('<IIIII',d,p)
        if nm==0: break
        dll=cstr(nm); lst=[]
        t=off(oft or ft)
        while True:
            v=struct.unpack_from('<Q',d,t)[0]
            if v==0: break
            if v>>63: lst.append('#%d'%(v&0xffff))
            else: lst.append(cstr((v&0x7fffffff)+2))
            t+=8
        res[dll]=lst; p+=20
    return res
if __name__=='__main__':
    cmd=sys.argv[1]; path=sys.argv[2]
    if cmd=='exports':
        for a,n in exports(path): print(hex(a),n)
    elif cmd=='imports':
        for dll,l in imports(path).items():
            print('==',dll,len(l))
            for n in l: print('  ',n)
    elif cmd=='name':
        ex=sorted(exports(path)); addrs=[a for a,_ in ex]
        for s in sys.argv[3:]:
            a=int(s,16); i=bisect.bisect_right(addrs,a)-1
            names=[n for x,n in ex if x==a]
            if names: print(s,'=',names[0])
            else: print(s,'~ after',ex[i][1],'+0x%x'%(a-ex[i][0]))
