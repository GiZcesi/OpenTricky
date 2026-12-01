"""Course logic file (.ssf PS2 / .xsf Xbox; same layout, version word differs): read into parts and write back
in SSX-Library SSFHandler.Save's layout. Effects are kept as raw records (each carries its own size), so retail
logic is copied byte for byte; only the sections a custom course changes are rebuilt."""
import struct
PS2_VERSION=bytes.fromhex('00181e00')

def _effects(d,start,off,count):
    out=[]; q=start+off
    for _ in range(count):
        mt,sz=struct.unpack_from('<II',d,q)
        out.append(d[q:q+sz]); q+=sz
    return out

class SSF:
    def __init__(s,d=None):
        s.u1,s.u2,s.u3=1966592,1053952,0.006
        s.slots=[];s.physics=[];s.collision=[];s.effects=[];s.functions=[];s.props=[];s.states=[];s.splines=[]
        if d: s._read(d)
    def _read(s,d):
        h=struct.unpack_from('<IIf16I',d,0); s.u1,s.u2,s.u3=h[:3]
        (ns,os_,np_,op,nc,oc,ne,oe,nf,of,no,oo,ni,oi,nl,ol)=h[3:]
        s.slots=[d[os_+28*i:os_+28*i+28] for i in range(ns)]
        for i in range(np_):
            o,size,cnt=struct.unpack_from('<3I',d,op+12*i); q=o; lst=[]
            for _ in range(cnt):
                end_al,ub,u2,u3=struct.unpack_from('<4I',d,q)
                body=16+24*4+12*(u3+1)+ub
                lst.append(d[q+4:q+body]); q+=body+end_al
            s.physics.append(lst)
        for i in range(nc):
            o,size,cnt=struct.unpack_from('<3I',d,oc+12*i); q=o; lst=[]
            for _ in range(cnt):
                fc,vc,al=struct.unpack_from('<3I',d,q); q+=12
                idx=list(struct.unpack_from(f'<{3*fc}I',d,q)); q+=12*fc+al
                v=d[q:q+16*vc]; q+=16*vc; n=d[q:q+16*fc]; q+=16*fc
                lst.append((idx,v,n))
            s.collision.append(lst)
        start=oe+8*ne
        s.effects=[_effects(d,start,*struct.unpack_from('<II',d,oe+8*i)[::-1]) for i in range(ne)]
        for i in range(nf):
            c,o=struct.unpack_from('<II',d,of+24*i); name=d[of+24*i+8:of+24*i+24]
            s.functions.append((name,_effects(d,start,o,c)))
        s.props=[d[oo+24*i:oo+24*i+24] for i in range(no)]
        s.states=list(struct.unpack_from(f'<{ni}i',d,oi))
        s.splines=[d[ol+8*i:ol+8*i+8] for i in range(nl)]
    def write(s):
        b=bytearray(76); al=lambda n:(-len(b))%n
        so=len(b); b+=b''.join(s.slots)
        po=len(b); b+=bytes(12*len(s.physics)+12*len(s.collision)+24*len(s.functions)+8*len(s.effects))
        E=len(b); eh=[]
        for lst in s.effects: eh.append((len(lst),len(b)-E)); b+=b''.join(lst)
        fh=[]
        for name,lst in s.functions: fh.append((len(lst),len(b)-E,name)); b+=b''.join(lst)
        b+=bytes(al(16)); ph=[]
        for lst in s.physics:
            o=len(b)
            for rec in lst:
                at=len(b); b+=bytes(4)+rec; pad=al(4) or 4; b+=bytes(pad); struct.pack_into('<I',b,at,pad)
            ph.append((o,len(b)-o,len(lst)))
        b+=bytes(al(16)); ch=[]
        for lst in s.collision:
            o=len(b)
            for idx,v,n in lst:
                at=len(b); b+=struct.pack('<3I',len(idx)//3,len(v)//16,0)+struct.pack(f'<{len(idx)}I',*idx)
                pad=al(16); b+=bytes(pad); struct.pack_into('<I',b,at+8,pad); b+=v+n
            ch.append((o,len(b)-o,len(lst)))
        oo=len(b); b+=b''.join(s.props)
        oi=len(b); b+=struct.pack(f'<{len(s.states)}i',*s.states)
        ol=len(b); b+=b''.join(s.splines)
        q=po
        for t in ph: struct.pack_into('<3I',b,q,*t); q+=12
        oc=q
        for t in ch: struct.pack_into('<3I',b,q,*t); q+=12
        of=q
        for c,o,name in fh: struct.pack_into('<II',b,q,c,o); b[q+8:q+24]=name; q+=24
        oe=q
        for t in eh: struct.pack_into('<II',b,q,*t); q+=8
        struct.pack_into('<IIf16I',b,0,s.u1,s.u2,s.u3,len(s.slots),so,len(s.physics),po,len(s.collision),oc,
                         len(s.effects),oe,len(s.functions),of,len(s.props),oo,len(s.states),oi,len(s.splines),ol)
        return bytes(b)
