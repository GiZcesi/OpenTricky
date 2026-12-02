"""PS2 .ssf -> Xbox .xsf: identical layout; version word changes; header float taken from an Xbox donor."""
XBOX_VERSION=bytes.fromhex('00181e00')
def convert_ssf(ps2, xbox_header_float=None):
    out=bytearray(ps2); out[4:8]=XBOX_VERSION
    if xbox_header_float is not None: out[8:12]=xbox_header_float
    return bytes(out)

def sanitize_collision(d):
    """Collision faces with zero area (all three corners on one line) carry a NaN face normal in Slopesmith/Snowknife
    output (84 of 135 collision models in SLAW-TRACKED; none in any retail course). A rider touching one gets a NaN
    position/orientation and is no longer drawn (same on PS2). Each such face is replaced by a copy of a valid face of
    the same part (indices and normal), so the section keeps its size and layout. Returns (bytes, faces fixed)."""
    import struct, math
    from ssf import ssf_header
    b=bytearray(d); n,o=ssf_header(d)['sections']['CollisionModels']; fixed=0
    for i in range(n):
        off,size,cnt=struct.unpack_from('<III',b,o+12*i); q=off
        for _ in range(cnt):
            fc,vc,al=struct.unpack_from('<III',b,q); q+=12; io=q; q+=12*fc+al; vo=q; q+=16*vc; no=q; q+=16*fc
            norms=[struct.unpack_from('<4f',b,no+16*f) for f in range(fc)]
            good=[f for f,nv in enumerate(norms) if all(math.isfinite(x) for x in nv) and any(nv[:3])]
            if not good: continue
            g=good[0]
            for f,nv in enumerate(norms):
                if f in good: continue
                b[io+12*f:io+12*f+12]=b[io+12*g:io+12*g+12]; b[no+16*f:no+16*f+16]=b[no+16*g:no+16*g+16]; fixed+=1
    return bytes(b),fixed

def sanitize_object_properties(d):
    """Object properties (24 B: u0, bounce, u16, u16 flags, surface, i16 collision mode, i16 model/physics index,
    i16 effect slot, i16). Collision mode 3 = physics object, whose index field is a physics entry. Retail never
    combines mode 3 with index -1 (1,063/1,063 mode-3 entries have a physics entry); Slopesmith writes mode 3 / -1
    for ordinary solid props (benches, cars, bins...). Hitting one leaves the rider in a broken state (invisible,
    shadow only, until reset), on PS2 and Xbox alike. Converted to mode 2 (box collision, index -1), the mode
    retail uses for solid props without their own collision model. Returns (bytes, entries fixed)."""
    import struct
    from ssf import ssf_header
    b=bytearray(d); n,o=ssf_header(d)['sections']['ObjectProperties']; fixed=0
    for i in range(n):
        mode,idx=struct.unpack_from('<hh',b,o+24*i+16)
        if mode==3 and idx<0: struct.pack_into('<h',b,o+24*i+16,2); fixed+=1
    return bytes(b),fixed

def retarget_instance_effects(d, old, new):
    """Rewrite every instance effect (main type 7: u32 instance, u32 effect) aimed at instance `old` to `new`, in
    the functions and the effect lists. Returns (bytes, effects changed)."""
    import struct
    from ssf import ssf_header
    b=bytearray(d); H=ssf_header(d)['sections']; En,Eo=H['Effects']; start=Eo+8*En; changed=0
    chains=[struct.unpack_from('<II',b,Eo+8*i) for i in range(En)]
    Fn,Fo=H['Functions']; chains+=[struct.unpack_from('<II',b,Fo+24*i) for i in range(Fn)]
    for cnt,off in chains:
        q=start+off
        for _ in range(cnt):
            mt,sz=struct.unpack_from('<ii',b,q)
            if mt==7 and struct.unpack_from('<I',b,q+8)[0]==old: struct.pack_into('<I',b,q+8,new); changed+=1
            if sz<=0: break
            q+=sz
    return bytes(b),changed
