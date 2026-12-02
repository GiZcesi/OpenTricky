import struct
NAMES=['EffectSlots','Physics','CollisionModels','Effects','Functions','ObjectProperties','Instances','Splines']
def ssf_header(d):
    h=struct.unpack_from('<IIf16I',d,0)
    return dict(u1=h[0],u2=h[1],u3=h[2],sections={n:(h[3+2*i],h[4+2*i]) for i,n in enumerate(NAMES)})
def sections(d):
    H=ssf_header(d)['sections']; offs=sorted(set(o for c,o in H.values() if o)|{len(d)}); out={}
    for n,(c,o) in H.items():
        if not o: out[n]=(c,b''); continue
        nxt=min(v for v in offs if v>o) if any(v>o for v in offs) else len(d); out[n]=(c,d[o:nxt])
    return out
